from __future__ import annotations

import argparse
import json
import sys
import time
from dataclasses import dataclass
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

import serial

EXPECTED_DEVICE_ID = 0x4C34
DEFAULT_PORT = "COM7"
COMMON_BAUDRATES = [115200, 57600, 38400, 19200, 9600]
DEFAULT_TIMEOUT_S = 0.25
INTER_FRAME_DELAY_S = 0.005
CONTEXT_FILE = Path(__file__).with_name("controller_test_context.json")
REPORT_FILE = Path(__file__).with_name("last_rs485_test_report.json")

FC_READ_HOLDING = 0x03
FC_READ_INPUT = 0x04
FC_WRITE_SINGLE = 0x06
FC_WRITE_MULTIPLE = 0x10

REG_DEVICE_INFO_START = 0x0000
REG_DEVICE_INFO_COUNT = 0x0010
REG_CMD_BLOCK_START = 0x0105
REG_CMD_BLOCK_COUNT = 0x0003
REG_MAX_PULSE_MS = 0x010A
REG_LAST_PULSE_BLOCK1_START = 0x010C
REG_LAST_PULSE_BLOCK1_COUNT = 0x0003
REG_LAST_PULSE_BLOCK2_START = 0x0110
REG_LAST_PULSE_BLOCK2_COUNT = 0x0003
REG_DI_STATE_START = 0x0200
REG_DI_STATE_COUNT = 0x0004
REG_MASTER_FAULT_FLAGS = 0x0300
REG_MASTER_CURRENT_MA = 0x0302
REG_MASTER_CURRENT_PEAK_MA = 0x0303
REG_WATCHDOG_RESET_COUNT = 0x030B
REG_LAST_RESET_REASON = 0x030C
REG_DIAG_BLOCK_START = 0x0320
REG_DIAG_BLOCK_COUNT = 0x0008
REG_CONFIG_BLOCK_START = 0x0400
REG_CONFIG_BLOCK_COUNT = 0x0007
REG_DI_VERIFY_BLOCK_START = 0x0420
REG_DI_VERIFY_BLOCK_COUNT = 0x0003

CMD_RESULT_NAMES = {
    0: "OK",
    1: "BUSY",
    2: "BAD_CHANNEL",
    3: "FAULT",
    4: "OVER_MAX",
    5: "CONFIG_NOT_SAVED",
    16: "WARNING_DI_MISSING",
    17: "WARNING_DI_LATE",
    18: "WARNING_CURRENT_BASELINE",
    19: "WARNING_COMBINED",
}

DIAG_STATUS_NAMES = {
    0: "OK",
    1: "OPEN",
    2: "SHORT",
    3: "OVERCURRENT",
    4: "DEGRADED",
    5: "NOT_CALIBRATED",
    6: "TIMEOUT",
    7: "INTERNAL_ERROR",
}

RESET_REASON_BITS = {
    0x01: "LOW_POWER",
    0x02: "WWDG",
    0x04: "IWDG",
    0x08: "SOFTWARE",
    0x10: "PIN_RESET",
    0x20: "BOR_POR",
    0x40: "OPTION_BYTE",
}


class ModbusError(Exception):
    pass


class ModbusTimeout(ModbusError):
    pass


class ModbusProtocolError(ModbusError):
    pass


class ModbusExceptionResponse(ModbusError):
    def __init__(self, address: int, function: int, code: int) -> None:
        self.address = address
        self.function = function
        self.code = code
        super().__init__(f"Modbus exception from node {address}: function 0x{function:02X}, code 0x{code:02X}")


@dataclass
class ScanHit:
    address: int
    baudrate: int
    device_id: int
    hw_version: int
    fw_version: int
    protocol_version: int
    node_addr_register: int
    channel_count: int
    di_count: int
    capabilities: int


class ContextStore:
    def __init__(self, path: Path) -> None:
        self.path = path

    def load(self) -> dict[str, Any]:
        if not self.path.exists():
            return {}
        return json.loads(self.path.read_text(encoding="utf-8"))

    def save(self, data: dict[str, Any]) -> None:
        self.path.write_text(json.dumps(data, indent=2, ensure_ascii=False), encoding="utf-8")

    def remember_scan(self, hit: ScanHit, port: str, hits: list[ScanHit]) -> dict[str, Any]:
        context = self.load()
        active = {
            "address": hit.address,
            "port": port,
            "baudrate": hit.baudrate,
            "device_id": hit.device_id,
            "hw_version": hit.hw_version,
            "fw_version": hit.fw_version,
            "protocol_version": hit.protocol_version,
            "node_addr_register": hit.node_addr_register,
            "channel_count": hit.channel_count,
            "di_count": hit.di_count,
            "capabilities": hit.capabilities,
            "last_seen_utc": utc_now(),
            "last_cmd_seq": int(context.get("active_device", {}).get("last_cmd_seq", 0)),
        }
        context["active_device"] = active
        context["last_scan"] = {
            "port": port,
            "hits": [scan_hit_to_dict(item) for item in hits],
            "scanned_at_utc": utc_now(),
        }
        self.save(context)
        return context

    def update_active(self, **fields: Any) -> dict[str, Any]:
        context = self.load()
        active = dict(context.get("active_device", {}))
        active.update(fields)
        active["last_seen_utc"] = utc_now()
        context["active_device"] = active
        self.save(context)
        return context


def utc_now() -> str:
    return datetime.now(timezone.utc).isoformat()


def scan_hit_to_dict(hit: ScanHit) -> dict[str, Any]:
    data = hit.__dict__.copy()
    data["device_id_hex"] = to_hex16(hit.device_id)
    data["hw_version_hex"] = to_hex16(hit.hw_version)
    data["fw_version_hex"] = to_hex16(hit.fw_version)
    data["protocol_version_hex"] = to_hex16(hit.protocol_version)
    data["capabilities_hex"] = to_hex16(hit.capabilities)
    return data


def to_hex16(value: int) -> str:
    return f"0x{value:04X}"


def crc16_modbus(data: bytes) -> int:
    crc = 0xFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            if crc & 0x0001:
                crc = (crc >> 1) ^ 0xA001
            else:
                crc >>= 1
    return crc & 0xFFFF


class ModbusSerialClient:
    def __init__(self, port: str, baudrate: int, timeout_s: float = DEFAULT_TIMEOUT_S) -> None:
        self.port = port
        self.baudrate = baudrate
        self.timeout_s = timeout_s
        self.ser: serial.Serial | None = None

    def __enter__(self) -> "ModbusSerialClient":
        self.ser = serial.Serial(
            port=self.port,
            baudrate=self.baudrate,
            bytesize=serial.EIGHTBITS,
            parity=serial.PARITY_NONE,
            stopbits=serial.STOPBITS_ONE,
            timeout=self.timeout_s,
            write_timeout=self.timeout_s,
            inter_byte_timeout=self.timeout_s,
        )
        return self

    def __exit__(self, exc_type, exc, tb) -> None:
        if self.ser is not None and self.ser.is_open:
            self.ser.close()

    def _require_serial(self) -> serial.Serial:
        if self.ser is None:
            raise RuntimeError("Serial port is not open")
        return self.ser

    def _read_exact(self, size: int) -> bytes:
        ser = self._require_serial()
        data = ser.read(size)
        if len(data) != size:
            raise ModbusTimeout(f"Timed out waiting for {size} bytes, got {len(data)}")
        return data

    def _exchange(self, address: int, function: int, payload: bytes) -> bytes:
        ser = self._require_serial()
        body = bytes([address, function]) + payload
        crc = crc16_modbus(body)
        frame = body + bytes([crc & 0xFF, (crc >> 8) & 0xFF])
        ser.reset_input_buffer()
        ser.write(frame)
        ser.flush()
        time.sleep(INTER_FRAME_DELAY_S)

        header = self._read_exact(2)
        response_address, response_function = header[0], header[1]
        if response_address != address:
            raise ModbusProtocolError(
                f"Unexpected node address in response: expected {address}, got {response_address}"
            )

        if response_function == (function | 0x80):
            tail = self._read_exact(3)
            response = header + tail
            self._validate_crc(response)
            raise ModbusExceptionResponse(address, function, tail[0])

        if response_function != function:
            raise ModbusProtocolError(
                f"Unexpected function in response: expected 0x{function:02X}, got 0x{response_function:02X}"
            )

        if function in (FC_READ_HOLDING, FC_READ_INPUT):
            byte_count = self._read_exact(1)[0]
            tail = self._read_exact(byte_count + 2)
            response = header + bytes([byte_count]) + tail
        elif function in (FC_WRITE_SINGLE, FC_WRITE_MULTIPLE):
            tail = self._read_exact(6)
            response = header + tail
        else:
            raise ModbusProtocolError(f"Unsupported host-side function 0x{function:02X}")

        self._validate_crc(response)
        return response

    @staticmethod
    def _validate_crc(frame: bytes) -> None:
        if len(frame) < 4:
            raise ModbusProtocolError("Frame too short to carry CRC")
        received = frame[-2] | (frame[-1] << 8)
        computed = crc16_modbus(frame[:-2])
        if received != computed:
            raise ModbusProtocolError(
                f"CRC mismatch: received 0x{received:04X}, computed 0x{computed:04X}"
            )

    def read_holding(self, address: int, start: int, count: int) -> list[int]:
        payload = start.to_bytes(2, "big") + count.to_bytes(2, "big")
        frame = self._exchange(address, FC_READ_HOLDING, payload)
        return unpack_registers(frame[3:-2])

    def read_input(self, address: int, start: int, count: int) -> list[int]:
        payload = start.to_bytes(2, "big") + count.to_bytes(2, "big")
        frame = self._exchange(address, FC_READ_INPUT, payload)
        return unpack_registers(frame[3:-2])

    def write_single(self, address: int, register: int, value: int) -> None:
        payload = register.to_bytes(2, "big") + value.to_bytes(2, "big")
        self._exchange(address, FC_WRITE_SINGLE, payload)

    def write_multiple(self, address: int, start: int, values: list[int]) -> None:
        count = len(values)
        data = b"".join(value.to_bytes(2, "big") for value in values)
        payload = (
            start.to_bytes(2, "big")
            + count.to_bytes(2, "big")
            + bytes([len(data)])
            + data
        )
        self._exchange(address, FC_WRITE_MULTIPLE, payload)


def unpack_registers(payload: bytes) -> list[int]:
    if len(payload) % 2 != 0:
        raise ModbusProtocolError(f"Register payload length must be even, got {len(payload)}")
    return [int.from_bytes(payload[index:index + 2], "big") for index in range(0, len(payload), 2)]


def decode_version(value: int) -> str:
    return f"{(value >> 8) & 0xFF}.{value & 0xFF}"


def decode_status_flags(value: int) -> dict[str, bool]:
    return {
        "master_switch_enabled": bool(value & (1 << 0)),
        "pulse_in_progress": bool(value & (1 << 1)),
        "di_event_overflow": bool(value & (1 << 2)),
        "di_verify_warning_latched": bool(value & (1 << 3)),
        "master_switch_fault_latched": bool(value & (1 << 4)),
        "config_dirty": bool(value & (1 << 5)),
        "channel_out_of_service_present": bool(value & (1 << 7)),
    }


def decode_pulse_flags(value: int) -> dict[str, bool]:
    return {
        "started": bool(value & (1 << 0)),
        "aborted": bool(value & (1 << 1)),
        "fault": bool(value & (1 << 2)),
    }


def decode_reset_reason_bits(value: int) -> dict[str, Any]:
    active = [name for bit, name in RESET_REASON_BITS.items() if value & bit]
    return {
        "raw": value,
        "raw_hex": to_hex16(value),
        "active_flags": active,
    }


def decode_minmax_current(value: int) -> dict[str, int]:
    return {
        "i_min_ma_approx": ((value >> 8) & 0xFF) * 10,
        "i_max_ma_approx": (value & 0xFF) * 10,
    }


def decode_di_snapshot(registers: list[int]) -> dict[str, Any]:
    if len(registers) != 4:
        raise ValueError(f"Expected 4 DI registers, got {len(registers)}")
    state_mask = registers[0] | ((registers[1] & 0x00FF) << 16)
    change_mask = registers[2] | ((registers[3] & 0x00FF) << 16)
    active_channels = [index + 1 for index in range(24) if (state_mask >> index) & 0x1]
    changed_channels = [index + 1 for index in range(24) if (change_mask >> index) & 0x1]
    return {
        "registers": {
            "di_state_lo": registers[0],
            "di_state_hi": registers[1],
            "di_change_lo": registers[2],
            "di_change_hi": registers[3],
        },
        "state_mask_hex": f"0x{state_mask:06X}",
        "change_mask_hex": f"0x{change_mask:06X}",
        "active_di": active_channels,
        "changed_di": changed_channels,
    }


def decode_device_info(registers: list[int]) -> dict[str, Any]:
    if len(registers) != REG_DEVICE_INFO_COUNT:
        raise ValueError(f"Expected {REG_DEVICE_INFO_COUNT} device-info registers, got {len(registers)}")
    uptime_seconds = (registers[10] << 16) | registers[11]
    return {
        "device_id": registers[0],
        "device_id_hex": to_hex16(registers[0]),
        "hw_version": registers[1],
        "hw_version_text": decode_version(registers[1]),
        "fw_version": registers[2],
        "fw_version_text": decode_version(registers[2]),
        "protocol_version": registers[3],
        "protocol_version_text": decode_version(registers[3]),
        "serial_hi": registers[4],
        "serial_lo": registers[5],
        "node_addr": registers[6],
        "channel_count": registers[7],
        "di_count": registers[8],
        "capabilities": registers[9],
        "capabilities_hex": to_hex16(registers[9]),
        "uptime_seconds": uptime_seconds,
        "status_flags": registers[12],
        "status_flags_hex": to_hex16(registers[12]),
        "status_flags_decoded": decode_status_flags(registers[12]),
        "active_channel": registers[13],
        "last_error": registers[14],
        "last_error_name": CMD_RESULT_NAMES.get(registers[14], f"UNKNOWN_{registers[14]}"),
        "reserved_000f": registers[15],
    }


def safe_read_block(
    client: ModbusSerialClient,
    address: int,
    function: int,
    start: int,
    count: int,
) -> dict[str, Any]:
    try:
        if function == FC_READ_HOLDING:
            values = client.read_holding(address, start, count)
        elif function == FC_READ_INPUT:
            values = client.read_input(address, start, count)
        else:
            raise ValueError(f"Unsupported read function 0x{function:02X}")
        return {
            "ok": True,
            "function": f"0x{function:02X}",
            "start": to_hex16(start),
            "count": count,
            "values": values,
            "values_hex": [to_hex16(value) for value in values],
        }
    except ModbusError as exc:
        return {
            "ok": False,
            "function": f"0x{function:02X}",
            "start": to_hex16(start),
            "count": count,
            "error": str(exc),
        }


def resolve_connection_args(args: argparse.Namespace, context: dict[str, Any]) -> tuple[str, list[int]]:
    active = context.get("active_device", {})
    port = args.port or active.get("port") or DEFAULT_PORT
    if isinstance(args.baud, str) and args.baud.lower() == "auto":
        baudrates = COMMON_BAUDRATES
    elif args.baud is not None:
        baudrates = [int(args.baud)]
    elif active.get("baudrate"):
        baudrates = [int(active["baudrate"])]
    else:
        baudrates = [COMMON_BAUDRATES[0]]
    return port, baudrates


def resolve_address(args: argparse.Namespace, context: dict[str, Any]) -> int:
    if getattr(args, "address", None) is not None:
        return int(args.address)
    active = context.get("active_device", {})
    if "address" in active:
        return int(active["address"])
    raise SystemExit("Адрес устройства неизвестен. Сначала выполните scan или укажите --address.")


def run_scan(args: argparse.Namespace, store: ContextStore) -> dict[str, Any]:
    context = store.load()
    port, baudrates = resolve_connection_args(args, context)
    hits: list[ScanHit] = []
    errors: list[dict[str, Any]] = []

    for baudrate in baudrates:
        try:
            with ModbusSerialClient(port, baudrate, timeout_s=args.timeout) as client:
                for address in range(args.start_address, args.end_address + 1):
                    try:
                        values = client.read_holding(address, REG_DEVICE_INFO_START, 4)
                        if len(values) != 4:
                            raise ModbusProtocolError(f"Expected 4 registers, got {len(values)}")
                        extra = client.read_holding(address, 0x0006, 4)
                        hit = ScanHit(
                            address=address,
                            baudrate=baudrate,
                            device_id=values[0],
                            hw_version=values[1],
                            fw_version=values[2],
                            protocol_version=values[3],
                            node_addr_register=extra[0],
                            channel_count=extra[1],
                            di_count=extra[2],
                            capabilities=extra[3],
                        )
                        if hit.device_id == EXPECTED_DEVICE_ID:
                            hits.append(hit)
                    except ModbusTimeout:
                        continue
                    except ModbusExceptionResponse as exc:
                        errors.append({
                            "address": address,
                            "baudrate": baudrate,
                            "error": str(exc),
                        })
                    except ModbusError as exc:
                        errors.append({
                            "address": address,
                            "baudrate": baudrate,
                            "error": str(exc),
                        })
        except serial.SerialException as exc:
            raise SystemExit(f"Не удалось открыть {port}: {exc}") from exc

        if hits:
            break

    report: dict[str, Any] = {
        "operation": "scan",
        "port": port,
        "baudrates_tried": baudrates,
        "scan_range": [args.start_address, args.end_address],
        "hits": [scan_hit_to_dict(hit) for hit in hits],
        "errors": errors,
        "timestamp_utc": utc_now(),
    }

    if hits:
        active_hit = hits[0]
        context = store.remember_scan(active_hit, port, hits)
        report["active_context"] = context["active_device"]
    return report


def read_di_snapshot(client: ModbusSerialClient, address: int) -> dict[str, Any]:
    return decode_di_snapshot(client.read_input(address, REG_DI_STATE_START, REG_DI_STATE_COUNT))


def next_cmd_seq(store: ContextStore) -> int:
    context = store.load()
    current = int(context.get("active_device", {}).get("last_cmd_seq", 0))
    return (current + 1) & 0xFFFF


def run_di(args: argparse.Namespace, store: ContextStore) -> dict[str, Any]:
    context = store.load()
    port, baudrates = resolve_connection_args(args, context)
    address = resolve_address(args, context)
    baudrate = baudrates[0]
    try:
        with ModbusSerialClient(port, baudrate, timeout_s=args.timeout) as client:
            snapshot = read_di_snapshot(client, address)
            device_info = decode_device_info(client.read_holding(address, REG_DEVICE_INFO_START, REG_DEVICE_INFO_COUNT))
    except serial.SerialException as exc:
        raise SystemExit(f"Не удалось открыть {port}: {exc}") from exc

    report = {
        "operation": "read_di",
        "port": port,
        "baudrate": baudrate,
        "address": address,
        "device_info": device_info,
        "di_snapshot": snapshot,
        "timestamp_utc": utc_now(),
    }
    store.update_active(address=address, port=port, baudrate=baudrate)
    return report


def run_pulse_lock2(args: argparse.Namespace, store: ContextStore) -> dict[str, Any]:
    context = store.load()
    port, baudrates = resolve_connection_args(args, context)
    address = resolve_address(args, context)
    baudrate = baudrates[0]
    sequence = next_cmd_seq(store) if args.seq is None else int(args.seq)
    wait_after_s = max(0.15, float(args.pulse_ms) / 1000.0 + 0.15)

    try:
        with ModbusSerialClient(port, baudrate, timeout_s=args.timeout) as client:
            client.write_multiple(address, 0x0100, [2, args.pulse_ms, 0, 0, 1, sequence])
            time.sleep(wait_after_s)
            cmd_regs = client.read_holding(address, REG_CMD_BLOCK_START, REG_CMD_BLOCK_COUNT)
            max_pulse = client.read_holding(address, REG_MAX_PULSE_MS, 1)[0]
            pulse_stats_1 = client.read_holding(address, REG_LAST_PULSE_BLOCK1_START, REG_LAST_PULSE_BLOCK1_COUNT)
            pulse_stats_2 = client.read_holding(address, REG_LAST_PULSE_BLOCK2_START, REG_LAST_PULSE_BLOCK2_COUNT)
            device_info = decode_device_info(client.read_holding(address, REG_DEVICE_INFO_START, REG_DEVICE_INFO_COUNT))
    except serial.SerialException as exc:
        raise SystemExit(f"Не удалось открыть {port}: {exc}") from exc

    cmd_result = cmd_regs[1]
    report = {
        "operation": "pulse_lock2",
        "port": port,
        "baudrate": baudrate,
        "address": address,
        "requested_channel": 2,
        "requested_pulse_ms": args.pulse_ms,
        "cmd_sequence": sequence,
        "device_info_after": device_info,
        "command_registers": {
            "cmd_seq": cmd_regs[0],
            "cmd_result": cmd_result,
            "cmd_result_name": CMD_RESULT_NAMES.get(cmd_result, f"UNKNOWN_{cmd_result}"),
            "default_pulse_ms": cmd_regs[2],
            "max_pulse_ms": max_pulse,
        },
        "last_pulse": {
            "current_peak_ma": pulse_stats_1[0],
            "actual_time_ms": pulse_stats_1[1],
            "flags": pulse_stats_1[2],
            "flags_decoded": decode_pulse_flags(pulse_stats_1[2]),
            "current_mean_ma": pulse_stats_2[0],
            "current_stddev_ma": pulse_stats_2[1],
            "current_minmax_raw": pulse_stats_2[2],
            "current_minmax_decoded": decode_minmax_current(pulse_stats_2[2]),
        },
        "wait_after_s": wait_after_s,
        "timestamp_utc": utc_now(),
    }
    store.update_active(address=address, port=port, baudrate=baudrate, last_cmd_seq=sequence)
    return report


def run_diagnostics(args: argparse.Namespace, store: ContextStore) -> dict[str, Any]:
    context = store.load()
    port, baudrates = resolve_connection_args(args, context)
    address = resolve_address(args, context)
    baudrate = baudrates[0]
    try:
        with ModbusSerialClient(port, baudrate, timeout_s=args.timeout) as client:
            report = {
                "operation": "diagnostics",
                "port": port,
                "baudrate": baudrate,
                "address": address,
                "device_info": decode_device_info(
                    client.read_holding(address, REG_DEVICE_INFO_START, REG_DEVICE_INFO_COUNT)
                ),
                "di_snapshot": read_di_snapshot(client, address),
                "implemented_blocks": {
                    "cmd_state": safe_read_block(client, address, FC_READ_HOLDING, REG_CMD_BLOCK_START, REG_CMD_BLOCK_COUNT),
                    "max_pulse": safe_read_block(client, address, FC_READ_HOLDING, REG_MAX_PULSE_MS, 1),
                    "last_pulse_block_1": safe_read_block(
                        client, address, FC_READ_HOLDING, REG_LAST_PULSE_BLOCK1_START, REG_LAST_PULSE_BLOCK1_COUNT
                    ),
                    "last_pulse_block_2": safe_read_block(
                        client, address, FC_READ_HOLDING, REG_LAST_PULSE_BLOCK2_START, REG_LAST_PULSE_BLOCK2_COUNT
                    ),
                    "master_fault_flags": safe_read_block(client, address, FC_READ_HOLDING, REG_MASTER_FAULT_FLAGS, 1),
                    "master_current": safe_read_block(client, address, FC_READ_HOLDING, REG_MASTER_CURRENT_MA, 1),
                    "master_current_peak": safe_read_block(client, address, FC_READ_HOLDING, REG_MASTER_CURRENT_PEAK_MA, 1),
                    "watchdog_reset_count": safe_read_block(client, address, FC_READ_HOLDING, REG_WATCHDOG_RESET_COUNT, 1),
                    "last_reset_reason": safe_read_block(client, address, FC_READ_HOLDING, REG_LAST_RESET_REASON, 1),
                    "diag_block": safe_read_block(client, address, FC_READ_HOLDING, REG_DIAG_BLOCK_START, REG_DIAG_BLOCK_COUNT),
                    "config_block": safe_read_block(client, address, FC_READ_HOLDING, REG_CONFIG_BLOCK_START, REG_CONFIG_BLOCK_COUNT),
                    "di_verify_block": safe_read_block(
                        client, address, FC_READ_HOLDING, REG_DI_VERIFY_BLOCK_START, REG_DI_VERIFY_BLOCK_COUNT
                    ),
                },
                "timestamp_utc": utc_now(),
            }
    except serial.SerialException as exc:
        raise SystemExit(f"Не удалось открыть {port}: {exc}") from exc

    diag_values = report["implemented_blocks"]["diag_block"].get("values", [])
    if len(diag_values) == REG_DIAG_BLOCK_COUNT:
        report["decoded_channel_diagnostics"] = {
            "diag_cmd_channel": diag_values[0],
            "diag_cmd_t_test_ms": diag_values[1],
            "diag_cmd_options": diag_values[2],
            "diag_result_status": diag_values[3],
            "diag_result_status_name": DIAG_STATUS_NAMES.get(diag_values[3], f"UNKNOWN_{diag_values[3]}"),
            "diag_result_i_measured_ma": diag_values[4],
            "diag_result_i_baseline_ma": diag_values[5],
            "diag_result_flags": diag_values[6],
            "diag_t_test_max_ms": diag_values[7],
        }

    reset_block = report["implemented_blocks"]["last_reset_reason"]
    if reset_block.get("ok") and reset_block.get("values"):
        value = reset_block["values"][0]
        report["last_reset_reason_decoded"] = decode_reset_reason_bits(value)

    store.update_active(address=address, port=port, baudrate=baudrate)
    return report


def run_full(args: argparse.Namespace, store: ContextStore) -> dict[str, Any]:
    scan_report = run_scan(args, store)
    if not scan_report.get("hits"):
        return {
            "operation": "full",
            "scan": scan_report,
            "error": "Контроллер на шине не найден",
            "timestamp_utc": utc_now(),
        }

    context = store.load()
    address = int(context["active_device"]["address"])
    nested = argparse.Namespace(**vars(args))
    nested.address = address
    di_report = run_di(nested, store)
    pulse_report = run_pulse_lock2(nested, store)
    diagnostics_report = run_diagnostics(nested, store)
    return {
        "operation": "full",
        "scan": scan_report,
        "di": di_report,
        "pulse_lock2": pulse_report,
        "diagnostics": diagnostics_report,
        "timestamp_utc": utc_now(),
    }


def run_self_test(_: argparse.Namespace, __: ContextStore) -> dict[str, Any]:
    body = bytes.fromhex("05 03 00 00 00 04")
    crc = crc16_modbus(body)
    di = decode_di_snapshot([0x0001, 0x0002, 0x0000, 0x0002])
    ok = (crc == 0x8D45) and (di["active_di"] == [1, 18]) and (di["changed_di"] == [18])
    return {
        "operation": "self_test",
        "crc_example_body": body.hex(" "),
        "crc_computed": f"0x{crc:04X}",
        "crc_expected": "0x8D45",
        "decoded_di_example": di,
        "ok": ok,
        "timestamp_utc": utc_now(),
    }


def write_report(report: dict[str, Any], output_path: Path | None) -> None:
    if output_path is None:
        output_path = REPORT_FILE if report.get("operation") == "full" else None
    if output_path is not None:
        output_path.write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding="utf-8")


def print_human_summary(report: dict[str, Any]) -> None:
    operation = report.get("operation")
    if operation == "scan":
        hits = report.get("hits", [])
        if hits:
            active = report.get("active_context", {})
            print(f"Найдено устройств: {len(hits)}. Активный адрес: {active.get('address')} @ {active.get('baudrate')} бод.")
        else:
            print("Устройства не найдены.")
    elif operation == "read_di":
        di = report["di_snapshot"]
        print(f"DI active: {di['active_di']} | changed: {di['changed_di']}")
    elif operation == "pulse_lock2":
        result_name = report["command_registers"]["cmd_result_name"]
        pulse_time = report["last_pulse"]["actual_time_ms"]
        print(f"Импульс канала 2: {result_name}, длительность={pulse_time} мс")
    elif operation == "diagnostics":
        current = report["implemented_blocks"]["master_current"].get("values", [None])[0]
        print(f"Диагностика прочитана. Текущий ток master: {current} мА")
    elif operation == "full":
        hits = report.get("scan", {}).get("hits", [])
        if hits:
            active = report["scan"].get("active_context", {})
            di = report["di"]["di_snapshot"]
            pulse_name = report["pulse_lock2"]["command_registers"]["cmd_result_name"]
            print(
                f"Full test: адрес {active.get('address')} @ {active.get('baudrate')} бод, "
                f"DI active={di['active_di']}, pulse_lock2={pulse_name}"
            )
        else:
            print(report.get("error", "Контроллер не найден"))
    elif operation == "self_test":
        print("Self-test OK" if report.get("ok") else "Self-test FAILED")


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="RS-485 / Modbus RTU HIL utility for l4-board-io-24")
    parser.add_argument("--port", default=None, help=f"COM-порт, по умолчанию контекст или {DEFAULT_PORT}")
    parser.add_argument(
        "--baud",
        default=None,
        help="Скорость (например 115200) или auto для перебора 115200/57600/38400/19200/9600",
    )
    parser.add_argument("--timeout", type=float, default=DEFAULT_TIMEOUT_S, help="Таймаут чтения ответа, секунды")
    parser.add_argument("--address", type=int, default=None, help="Адрес узла 1..16; если не задан, берётся из контекста")
    parser.add_argument("--output", type=Path, default=None, help="Путь для сохранения JSON-отчёта")

    subparsers = parser.add_subparsers(dest="command", required=True)

    scan = subparsers.add_parser("scan", help="Просканировать адреса 1..16 и запомнить активный найденный адрес")
    scan.add_argument("--start-address", type=int, default=1)
    scan.add_argument("--end-address", type=int, default=16)

    subparsers.add_parser("di", help="Считать состояние DI (регистры 0x0200..0x0203)")

    pulse = subparsers.add_parser("pulse-lock2", help="Запустить импульс открытия замка на канале 2")
    pulse.add_argument("--pulse-ms", type=int, default=300, help="Длительность импульса, мс")
    pulse.add_argument("--seq", type=int, default=None, help="Явно задать CMD_SEQ; обычно не требуется")

    subparsers.add_parser("diagnostics", help="Прочитать диагностику и другие внедрённые регистры MODBUS")
    full = subparsers.add_parser("full", help="Выполнить scan + DI + pulse-lock2 + diagnostics")
    full.add_argument("--start-address", type=int, default=1)
    full.add_argument("--end-address", type=int, default=16)

    subparsers.add_parser("self-test", help="Проверить CRC и локальный декодер без оборудования")
    return parser


def main() -> int:
    parser = build_parser()
    args = parser.parse_args()
    store = ContextStore(CONTEXT_FILE)

    commands = {
        "scan": run_scan,
        "di": run_di,
        "pulse-lock2": run_pulse_lock2,
        "diagnostics": run_diagnostics,
        "full": run_full,
        "self-test": run_self_test,
    }

    try:
        report = commands[args.command](args, store)
        write_report(report, args.output)
        print_human_summary(report)
        print(json.dumps(report, indent=2, ensure_ascii=False))
        return 0 if report.get("error") is None and report.get("ok", True) else 1
    except KeyboardInterrupt:
        print("Операция прервана пользователем.", file=sys.stderr)
        return 130
    except ModbusError as exc:
        print(f"Ошибка Modbus: {exc}", file=sys.stderr)
        return 2
    except serial.SerialException as exc:
        print(f"Ошибка COM-порта: {exc}", file=sys.stderr)
        return 3


if __name__ == "__main__":
    raise SystemExit(main())

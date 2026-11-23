#ifndef MODBUS_RTU_H
#define MODBUS_RTU_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Minimal, HAL-free Modbus RTU slave PDU processor (plan Этап 14 / PR10).
 *
 * The module owns only framing, CRC, address filtering and function dispatch.
 * It never touches hardware: register semantics are supplied by the caller
 * through a ModbusInterface. This keeps the protocol layer fully host-testable
 * and keeps power-path control out of the parser (AGENTS.md §16: a protocol
 * command must not drive GPIO directly).
 *
 * Supported function codes: 0x03, 0x04, 0x06, 0x10.
 */

#define MODBUS_FC_READ_HOLDING   (0x03U)
#define MODBUS_FC_READ_INPUT     (0x04U)
#define MODBUS_FC_WRITE_SINGLE   (0x06U)
#define MODBUS_FC_WRITE_MULTIPLE (0x10U)

#define MODBUS_EXC_ILLEGAL_FUNCTION (0x01U)
#define MODBUS_EXC_ILLEGAL_ADDRESS  (0x02U)
#define MODBUS_EXC_ILLEGAL_VALUE    (0x03U)
#define MODBUS_EXC_DEVICE_FAILURE   (0x04U)

#define MODBUS_BROADCAST_ADDRESS    (0x00U)
#define MODBUS_MAX_READ_REGISTERS   (0x7DU)  /* 125, per Modbus spec */
#define MODBUS_MAX_WRITE_REGISTERS  (0x7BU)  /* 123, per Modbus spec */

typedef struct ModbusInterface
{
  uint8_t node_address;                                   /* 1..247 (1..16 here) */

  /* Read one 16-bit register. Return false for an unimplemented address. */
  bool (*read_register)(void *ctx, uint16_t address, uint16_t *value);

  /* Pure preflight. Success guarantees write_register accepts this pair. */
  uint8_t (*validate_write)(void *ctx, uint16_t address, uint16_t value);

  /* Stage one 16-bit register write. Return a Modbus exception code (0 = ok). */
  uint8_t (*write_register)(void *ctx, uint16_t address, uint16_t value);

  /* Called once after a fully validated write transaction (0x06 / 0x10). May be
   * NULL. This is where the device may act on staged command registers. */
  void (*commit_write)(void *ctx);

  void *ctx;
} ModbusInterface;

/*
 * Process one received RTU frame (address .. CRC inclusive) and build a
 * response frame (including CRC) into resp. Returns the response length, or 0
 * when no response must be sent (wrong CRC, wrong/broadcast address, or a
 * malformed frame). resp_capacity must be >= 256 for worst-case reads.
 */
uint16_t Modbus_ProcessFrame(const ModbusInterface *iface,
                             const uint8_t *req, uint16_t req_len,
                             uint8_t *resp, uint16_t resp_capacity);

#endif /* MODBUS_RTU_H */

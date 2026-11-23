#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include <stdint.h>

#define LOCK_PULSE_MS              (300U)
#define BREAK_BEFORE_MAKE_MS       (2U)
#define FLYBACK_BLANKING_MS        (5U)
#define HARD_SAFETY_LIMIT_MS       (700U)
#define TEST_DEBOUNCE_MS           (30U)
#define STARTUP_LED_ON_MS          (150U)
#define STARTUP_LED_OFF_MS         (100U)
#define STARTUP_LED_BLINKS         (5U)
#define STATUS_HEARTBEAT_MS        (500U)

/*
 * RS-485 / Modbus RTU identity and limits (plan Этап 14 / PR10).
 * Protocol register map: docs/hardware-reference/.../09-protocol.md.
 */
#define MODBUS_DEVICE_ID           (0x4C34U)  /* "L4" */
#define MODBUS_HW_VERSION          (0x0100U)  /* major<<8 | minor -> 1.0 */
#define MODBUS_FW_VERSION          (0x0102U)  /* FW 1.2 */
#define MODBUS_PROTOCOL_VERSION    (0x0101U)  /* protocol 1.1 */
/*
 * bit0=double pulse (not yet), bit1=DI events, bit2=current sense.
 *
 * bit2 (current sense) is SET for the current HIL hardware variant: U2 top
 * marking is `1HC100Q` and the SNS node is wired to PB2/ADC1_IN10 with a
 * 1.2 kOhm resistor to GND. 2026-08-08 HIL data shows usable analog SNS
 * telemetry: a normal lock on channel 2 stays below ADC full-scale, while a
 * shorted solenoid on channel 3 drives raw ADC to 4095 and is classified as
 * fault-level/overcurrent.
 */
#define MODBUS_CAPABILITIES        (0x0006U)
#define MODBUS_CHANNEL_COUNT       (24U)
#define MODBUS_DI_COUNT            (24U)

/*
 * Command-duration limits. The protocol MAX_PULSE_MS is clamped to this
 * application ceiling, which itself stays below the compile-time hard safety
 * limit (HARD_SAFETY_LIMIT_MS). A protocol command can never raise the hard
 * cutoff (AGENTS.md §8, §17).
 */
#define MODBUS_MIN_PULSE_MS        (50U)
#define MODBUS_MAX_PULSE_MS        (500U)
#define MODBUS_DEFAULT_PULSE_MS    (LOCK_PULSE_MS)

/*
 * Current HIL hardware fact (2026-08-08): U2 top marking is `1HC100Q` and
 * `SNS` is connected to GND through 1.2 kOhm. The formula below is kept as a
 * provisional linear SNS conversion for telemetry; raw ADC metrics and
 * saturation/fault flags are authoritative for PCB tuning until the exact
 * datasheet ratio for this BOM variant is re-confirmed.
 *
 *   VCS[mV]  = ADC_RAW * ADC_VREF_MV / ADC_FULL_SCALE
 *   IOUT[mA] = VCS[mV] * CS_K_FACTOR / CS_RCS_OHM
 *
 * RCS = 1200 R. A raw reading at or above CS_ADC_SATURATION_RAW is treated
 * as a fault-level indication rather than a literal high current.
 */
#define CS_RCS_OHM                 (1200U)
#define CS_K_FACTOR                (500U)
#define ADC_VREF_MV                (3300U)
#define ADC_FULL_SCALE             (4095U)
#define CS_ADC_SATURATION_RAW      (4090U)

/*
 * Field calibration multiplier, applied AFTER the physical VCS -> mA formula
 * above, as CS_CAL_NUM/CS_CAL_DEN. Default 1:1 (no-op).
 *
 * IMPORTANT: do not derive this from any pre-2026-08 HIL data taken before
 * the actual 1HC100Q/SNS hardware variant was identified. For PCB tuning,
 * prefer raw ADC telemetry first; adjust CS_CAL_NUM/DEN only after comparing
 * this exact firmware and board population against an external current
 * reference.
 *
 * Sampling time has been corrected to 160.5 cycles (main.c) and a settle
 * margin added (CS_SETTLE_SAMPLES_TO_SKIP below). Only adjust the multiplier
 * after re-running HIL pulse tests on this exact board variant.
 */
#define CS_CAL_NUM                 (1U)
#define CS_CAL_DEN                 (1U)

/*
 * Number of CurrentSense_Sample() calls to discard at the start of every
 * pulse before samples are accepted into the peak/mean/stddev accumulators.
 * For the current HIL goal (silent boundary polling) this must be zero: a
 * 1 ms diagnostic pulse only gets one polled ADC conversion, and that first
 * sample is enough to separate OPEN / NORMAL / SATURATED-short classes.
 * Long pulse telemetry can still interpret raw_first/raw_last dynamics.
 */
#define CS_SETTLE_SAMPLES_TO_SKIP  (0U)

/*
 * Time to hold after DIAG_EN is asserted (Channel_Select()) before
 * MASTER_SW_EN is allowed to turn the load on (CHANNEL_STATE_DIAG_SETTLE).
 *
 * Board fact: PA15 does not drive TPS1H100 DIAG_EN directly. It goes through
 * a resistive divider, PA15 --10k-- node --100k-- GND, node = DIAG_EN. Two
 * consequences:
 *   1. Open-circuit HIGH level at the TPS1H100 pin is only
 *      3.3V * 100k/(10k+100k) ~= 3.0 V, not the full 3.3 V rail. If the
 *      TPS1H100 DIAG_EN input has any internal pull-down (common on TI smart
 *      high-side switch enable pins, to default-disable when floating), the
 *      external 100k forms a further divider with it and the real HIGH level
 *      at the die could be measurably lower than 3.0 V. This must be
 *      confirmed with a DMM directly at the TPS1H100 DIAG_EN pin (not at
 *      PA15) during a real pulse -- see 04-master-switch.md HIL finding.
 *   2. Previously the firmware asserted DIAG_EN and MASTER_SW_EN back to
 *      back in the same function call (Channel_Select() then, a few
 *      instructions later, HAL_GPIO_WritePin(MASTER_SW_EN...)) with zero
 *      settle time. Even if the divider's RC settles in microseconds, the
 *      TPS1H100 datasheet's own DIAG_EN-to-CS-valid propagation delay was
 *      given no margin at all.
 *
 * CHANNEL_STATE_DIAG_SETTLE inserts an explicit, bounded wait between the two
 * so both effects have time to resolve before power (and current-sense
 * sampling) starts. Value is a bring-up-safe guess (loop granularity is
 * HAL_GetTick(), 1 ms); tighten once the real DIAG_EN pin voltage/timing has
 * been measured on hardware.
 */
#define DIAG_EN_SETTLE_MS         (2U)

/*
 * Channel power-line diagnostics (plan Этап 16 / PR12).
 * Source: docs/hardware-reference/l4-board-io-24/docs/12-diagnostics.md,
 * docs/hardware-reference/l4-board-io-24/docs/04-master-switch.md, AGENTS.md §18.
 *
 * The diagnostic pulse is a very short Channel_Start() (same state machine,
 * same independent hard timeout as a normal pulse), not a separate power
 * path. DIAG_T_TEST_MAX_MS is a compile-time ceiling: a protocol command can
 * never raise it (AGENTS.md §17 applies equally to diagnostic pulses).
 */
#define DIAG_T_TEST_MAX_MS          (10U)  /* HIL/manual ceiling; protocol cannot raise it */
#define DIAG_T_TEST_DEFAULT_MS      (1U)   /* shortest polling-compatible probe; saturation cuts off earlier */
#define DIAG_SWEEP_GAP_MS           (20U)  /* pause between sweep/calibration pulses */
#define DIAG_CALIBRATION_PULSES     (3U)   /* averaged pulses per baseline calibration */
#define DIAG_OPEN_THRESHOLD_MA      (50U)  /* below this -> OPEN (near-zero current) */
#define DIAG_BASELINE_TOLERANCE_PCT (40U)  /* +/- band around baseline -> OK */

/*
 * Configuration storage (plan Этап 17 / PR13). Versioned record with a CRC16
 * trailer, held in the last 2 KB flash page (reserved for this purpose in
 * STM32G071K8UX_FLASH.ld: the linker-visible FLASH region is shrunk to 62K so
 * application code can never be placed over this page).
 *
 * Only settings explicitly wired into runtime code below actually change
 * behaviour; everything else is stored/validated/exposed over Modbus but not
 * yet consulted at runtime (documented per-field in config_store.c/h).
 */
#define CONFIG_MAGIC                 (0x4C344346UL) /* "L4CF" */
#define CONFIG_VERSION               (1U)
#define CONFIG_FLASH_ADDR            (0x0800F800UL) /* last page, STM32G071K8: 32 x 2 KB */
#define CONFIG_FLASH_PAGE            (31U)
#define CONFIG_SAVE_MIN_INTERVAL_MS  (5000U)        /* rate-limit flash writes */

#define CONFIG_SAVE_KEY              (0xA55AU)
#define CONFIG_RESET_KEY             (0xDEADU)
#define CONFIG_FACTORY_DEFAULT_KEY   (0xCAFEU)

#define CONFIG_BAUD_CODE_9600        (0U)
#define CONFIG_BAUD_CODE_19200       (1U)
#define CONFIG_BAUD_CODE_38400       (2U)
#define CONFIG_BAUD_CODE_57600       (3U)
#define CONFIG_BAUD_CODE_115200      (4U)

#define CONFIG_DI_DEBOUNCE_MIN_MS         (1U)
#define CONFIG_DI_DEBOUNCE_MAX_MS         (50U)
#define CONFIG_DI_DEBOUNCE_DEFAULT_MS     (10U)
/*
 * Runtime TIC input refresh cadence. INT_N events still trigger an immediate
 * read, but this bounded fallback keeps Modbus DI_STATE registers live if an
 * EXTI edge is missed or INT_N is already asserted before interrupts are armed.
 */
#define DI_POLL_INTERVAL_MS               (10U)
#define CONFIG_DI_VERIFY_WINDOW_MAX_MS    (5000U)
#define CONFIG_DI_VERIFY_WINDOW_DEFAULT_MS (500U)
#define CONFIG_DI_MISSING_STREAK_DEFAULT  (5U)
#define CONFIG_DI_MISSING_TOTAL_DEFAULT   (50U)

#endif /* APP_CONFIG_H */

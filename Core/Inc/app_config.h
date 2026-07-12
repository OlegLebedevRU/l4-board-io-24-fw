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

#define LOCK_TEST_CHANNEL          (2U)

/*
 * RS-485 / Modbus RTU identity and limits (plan Этап 14 / PR10).
 * Protocol register map: docs/hardware-reference/.../09-protocol.md.
 */
#define MODBUS_DEVICE_ID           (0x4C34U)  /* "L4" */
#define MODBUS_HW_VERSION          (0x0100U)  /* major<<8 | minor -> 1.0 */
#define MODBUS_FW_VERSION          (0x0100U)  /* FW 1.0 */
#define MODBUS_PROTOCOL_VERSION    (0x0100U)  /* protocol 1.0 */
/* bit0=double pulse (not yet), bit1=DI events, bit2=current sense (PR11). */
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
 * Local TEST_N button semantics. Per AGENTS.md §10 the two modes must never be
 * mixed silently; the active mode is selected explicitly here.
 *
 *  TEST_MODE_BRINGUP_PULSE   - a debounced press emits one pulse on
 *                              LOCK_TEST_CHANNEL (the validated first-version
 *                              bring-up behaviour).
 *  TEST_MODE_SERVICE_AT_BOOT - reserved: TEST_N is only evaluated at boot to
 *                              enter a dedicated service test (not yet built).
 */
#define TEST_MODE_BRINGUP_PULSE    (1U)
#define TEST_MODE_SERVICE_AT_BOOT  (2U)
#define TEST_BUTTON_MODE           TEST_MODE_BRINGUP_PULSE

/*
 * TPS1H100BQPWPRQ1 CS/SNS current-sense conversion (plan Этап 15 / PR11).
 * Source: docs/hardware-reference/l4-board-io-24/docs/04-master-switch.md.
 *
 *   VCS[mV]  = ADC_RAW * ADC_VREF_MV / ADC_FULL_SCALE
 *   IOUT[mA] = VCS[mV] * CS_K_FACTOR / CS_RCS_OHM
 *
 * RCS = 330 R, K ~= 500 (IOUT/ICS). At full-scale ADC_RAW=4095 this yields
 * ~5000 mA, above the nominal 4 A working range on purpose: the TPS1H100
 * fault-level VCS,H can exceed the 3.3 V ADC window, and a raw reading at or
 * above CS_ADC_SATURATION_RAW must be treated as a fault-level indication
 * rather than a literal high current (04-master-switch.md, "Выбор RCS").
 */
#define CS_RCS_OHM                 (330U)
#define CS_K_FACTOR                (500U)
#define ADC_VREF_MV                (3300U)
#define ADC_FULL_SCALE             (4095U)
#define CS_ADC_SATURATION_RAW      (4090U)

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
#define DIAG_T_TEST_MAX_MS          (10U)  /* HW doc: 10 ms maximum recommended */
#define DIAG_T_TEST_DEFAULT_MS      (4U)   /* HW doc: 3..5 ms typical */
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
#define CONFIG_DI_VERIFY_WINDOW_MAX_MS    (5000U)
#define CONFIG_DI_VERIFY_WINDOW_DEFAULT_MS (500U)
#define CONFIG_DI_MISSING_STREAK_DEFAULT  (5U)
#define CONFIG_DI_MISSING_TOTAL_DEFAULT   (50U)

#endif /* APP_CONFIG_H */

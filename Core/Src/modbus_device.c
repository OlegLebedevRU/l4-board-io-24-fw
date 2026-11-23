#include "modbus_device.h"

#include "app_config.h"
#include "channel_diagnostics.h"
#include "channel_output.h"
#include "config_store.h"
#include "crc16.h"
#include "di_service.h"
#include "dip_address.h"
#include "modbus_rtu.h"
#include "local_test.h"
#include "reset_reason.h"
#include "rs485_transport.h"

#include "stm32g0xx_hal.h"
#include "tic10x24.h"

#include <stddef.h>

/* --- Register addresses (subset of docs/.../09-protocol.md) -------------- */
#define REG_DEVICE_ID          (0x0000U)
#define REG_HW_VERSION         (0x0001U)
#define REG_FW_VERSION         (0x0002U)
#define REG_PROTOCOL_VERSION   (0x0003U)
#define REG_SERIAL_HI          (0x0004U)
#define REG_SERIAL_LO          (0x0005U)
#define REG_NODE_ADDR          (0x0006U)
#define REG_CHANNEL_COUNT      (0x0007U)
#define REG_DI_COUNT           (0x0008U)
#define REG_CAPABILITIES       (0x0009U)
#define REG_UPTIME_HI          (0x000AU)
#define REG_UPTIME_LO          (0x000BU)
#define REG_STATUS_FLAGS       (0x000CU)
#define REG_ACTIVE_CHANNEL     (0x000DU)
#define REG_LAST_ERROR         (0x000EU)
#define REG_RESERVED_000F      (0x000FU)

#define REG_CMD_CHANNEL        (0x0100U)
#define REG_CMD_PULSE_MS       (0x0101U)
#define REG_CMD_PULSE2_MS      (0x0102U)
#define REG_CMD_GAP_MS         (0x0103U)
#define REG_CMD_OPTIONS        (0x0104U)
#define REG_CMD_SEQ            (0x0105U)
#define REG_CMD_RESULT         (0x0106U)
#define REG_DEFAULT_PULSE_MS   (0x0107U)
#define REG_MAX_PULSE_MS       (0x010AU)
#define REG_LAST_PULSE_TIME    (0x010DU)
#define REG_LAST_PULSE_FLAGS   (0x010EU)
#define REG_LAST_PULSE_SAMPLE_COUNT   (0x010FU)
#define REG_LAST_PULSE_CURRENT       (0x010CU)
#define REG_LAST_PULSE_I_MEAN_MA     (0x0110U)
#define REG_LAST_PULSE_I_STDDEV_MA   (0x0111U)
#define REG_LAST_PULSE_I_MINMAX_MA   (0x0112U)
#define REG_LAST_PULSE_RAW_MEAN      (0x0117U)
#define REG_LAST_PULSE_RAW_STDDEV    (0x0118U)
#define REG_LAST_PULSE_RAW_MIN       (0x0119U)
#define REG_LAST_PULSE_RAW_MAX       (0x011AU)
#define REG_LAST_PULSE_RAW_FIRST     (0x011BU)
#define REG_LAST_PULSE_RAW_LAST      (0x011CU)
#define REG_LAST_PULSE_SAT_COUNT     (0x011DU)
#define REG_LAST_PULSE_SETTLE_SKIPS  (0x011EU)
#define REG_LAST_PULSE_HIL_SAMPLE_COUNT (0x011FU)

#define REG_DI_STATE_LO        (0x0200U)
#define REG_DI_STATE_HI        (0x0201U)
#define REG_DI_CHANGE_LO       (0x0202U)
#define REG_DI_CHANGE_HI       (0x0203U)

#define REG_CHAN_DI_MAP_BASE   (0x0140U) /* + (N-1) for physical channel N=1..24 */

#define REG_MASTER_FAULT_FLAGS (0x0300U)
#define REG_MASTER_CURRENT_MA       (0x0302U)
#define REG_MASTER_CURRENT_PEAK_MA  (0x0303U)
#define REG_WDG_RESET_COUNT    (0x030BU)
#define REG_LAST_RESET_REASON  (0x030CU)

#define REG_DIAG_CMD_CHANNEL          (0x0320U)
#define REG_DIAG_CMD_T_TEST_MS        (0x0321U)
#define REG_DIAG_CMD_OPTIONS          (0x0322U)
#define REG_DIAG_RESULT_STATUS        (0x0323U)
#define REG_DIAG_RESULT_I_MEASURED_MA (0x0324U)
#define REG_DIAG_RESULT_I_BASELINE_MA (0x0325U)
#define REG_DIAG_RESULT_FLAGS         (0x0326U)
#define REG_DIAG_T_TEST_MAX_MS        (0x0327U)

/*
 * Aggregated per-channel lock/solenoid presence map (plan Р­С‚Р°Рї 16 ext,
 * request "РґРёР°РіРЅРѕСЃС‚РёРєР° РЅР°Р»РёС‡РёСЏ РїРѕРґРєР»СЋС‡РµРЅРЅРѕРіРѕ Р·Р°РјРєР°"). Populated from the
 * per-channel results of the most recent diagnostic test/sweep/calibration
 * on each channel (channel_diagnostics.c RecordChannelResult()); a channel
 * never tested since boot reads 0 in both masks. Bit N-1 = physical channel
 * N (1..24), *_LO = channels 1..16, *_HI = channels 17..24 (upper byte 0).
 */
#define REG_DIAG_LOCK_PRESENT_LO      (0x0328U)
#define REG_DIAG_LOCK_PRESENT_HI      (0x0329U)
#define REG_DIAG_LOCK_FAULT_LO        (0x032AU)
#define REG_DIAG_LOCK_FAULT_HI        (0x032BU)

#define REG_OPEN_SEQ                   (0x0130U)
#define REG_OPEN_CHANNEL               (0x0131U)
#define REG_OPEN_STATE                 (0x0132U)
#define REG_OPEN_RESULT                (0x0133U)
#define REG_TESTED_LO                  (0x032CU)
#define REG_TESTED_HI                  (0x032DU)
#define REG_TEST_CHANNEL               (0x032EU)
#define REG_TEST_MS                    (0x032FU)
#define REG_TEST_SEQ                   (0x0330U)
#define REG_TEST_RECEIPT_CHANNEL       (0x0331U)
#define REG_TEST_STATE                 (0x0332U)
#define REG_TEST_STATUS                (0x0333U)
#define REG_TEST_CURRENT               (0x0334U)
#define REG_TEST_BASELINE              (0x0335U)
#define REG_TEST_FLAGS                 (0x0336U)
#define REG_TEST_SUBMIT_RESULT         (0x0337U)
#define REG_CONFIG_RESULT              (0x0407U)

/* DIAG_CMD_OPTIONS bits (protocol 0x0322). */
#define DIAG_OPT_START      (1U << 0)
#define DIAG_OPT_SWEEP_ALL  (1U << 1)
#define DIAG_OPT_CALIBRATE  (1U << 2)

/* Configuration and service registers (plan Р­С‚Р°Рї 17 / PR13). */
#define REG_SERIAL_BAUD_CODE     (0x0400U)
#define REG_MODBUS_PARITY_MODE   (0x0401U)
#define REG_NODE_OPTIONS         (0x0402U)
#define REG_SAVE_CONFIG_KEY      (0x0403U)
#define REG_RESET_KEY            (0x0404U)
#define REG_FACTORY_DEFAULT_KEY  (0x0405U)
#define REG_CONFIG_CRC           (0x0406U)

#define REG_DI_VERIFY_WINDOW_MS    (0x0420U)
#define REG_DI_MISSING_STREAK_MAX  (0x0421U)
#define REG_DI_MISSING_TOTAL_MAX   (0x0422U)

/* CMD_OPTIONS bits. */
#define CMD_OPT_START          (1U << 0)
#define CMD_OPT_ABORT          (1U << 1)
#define CMD_OPT_USE_DEFAULTS   (1U << 2)

/* LAST_PULSE_FLAGS bits. */
#define PULSE_FLAG_STARTED     (1U << 0)
#define PULSE_FLAG_ABORTED     (1U << 1)
#define PULSE_FLAG_FAULT       (1U << 2)

/* STATUS_FLAGS bits (subset). */
#define STATUS_MASTER_SW_ON    (1U << 0)
#define STATUS_PULSE_ACTIVE    (1U << 1)
#define STATUS_DI_OVERFLOW     (1U << 2)
#define STATUS_MASTER_FAULT    (1U << 4)
/* Bit 6: TIC10024-Q1 bring-up failed or the DI snapshot is currently
 * untrusted (Tic_Configure() failure, SPI/parity error, etc). Was
 * previously invisible over Modbus: DI would silently stay all-zero
 * forever with no observable cause. */
#define STATUS_DI_FAULT        (1U << 6)

enum ReceiptState {
  RECEIPT_EMPTY, RECEIPT_RUNNING, RECEIPT_COMPLETE, RECEIPT_CANCELLED, RECEIPT_FAILED
};

typedef struct
{
  uint8_t  node_address;

  /* Writable command block (holding registers). */
  uint16_t cmd_channel;
  uint16_t cmd_pulse_ms;
  uint16_t cmd_pulse2_ms;
  uint16_t cmd_gap_ms;
  uint16_t cmd_options;
  uint16_t cmd_seq;
  uint16_t default_pulse_ms;
  uint16_t max_pulse_ms;

  /* Read-back status. */
  uint16_t cmd_result;
  uint16_t last_error;
  uint16_t last_pulse_time;
  uint16_t last_pulse_flags;
  uint16_t active_channel;

  /* Idempotency token of the last accepted start/abort. */
  uint16_t last_accepted_seq;
  bool     seq_valid;

  uint16_t open_channel, open_duration, open_options, open_result, open_state;
  uint16_t diag_seq, diag_duration, diag_owner_channel, diag_state;
  uint16_t diag_status, diag_ma, diag_baseline, diag_flags;
  uint16_t requested_diag_seq;
  bool diag_seq_valid, diag_submit;
  uint16_t diag_submit_result, config_result;

  uint16_t watchdog_reset_count;

  /* Diagnostic command block (holding registers), plan Р­С‚Р°Рї 16 / PR12. */
  uint16_t diag_channel;
  uint16_t diag_t_test_ms;
  uint16_t diag_options;

  /* Config/service key registers (holding registers), plan Р­С‚Р°Рї 17 / PR13.
   * Staged here and acted on once in ModbusDevice_CommitWrite(). */
  uint16_t save_config_key;
  uint16_t reset_key;
  uint16_t factory_default_key;
} ModbusDeviceState;

static ModbusDeviceState g_dev;
static ModbusInterface g_iface;

uint32_t ModbusDevice_UptimeSeconds(void)
{
  return HAL_GetTick() / 1000U;
}

static uint16_t ModbusDevice_StatusFlags(void)
{
  uint16_t flags = 0U;
  ChannelState state = Channel_GetState();

  if ((state == CHANNEL_STATE_PULSE_ACTIVE) || (state == CHANNEL_STATE_FLYBACK))
  {
    flags |= (STATUS_MASTER_SW_ON | STATUS_PULSE_ACTIVE);
  }
  else if (state == CHANNEL_STATE_BREAK_BEFORE_MAKE || state == CHANNEL_STATE_DIAG_SETTLE)
  {
    flags |= STATUS_PULSE_ACTIVE;
  }

  if (DiService_OverflowCount() != 0U)
  {
    flags |= STATUS_DI_OVERFLOW;
  }
  if (Channel_HasFault())
  {
    flags |= STATUS_MASTER_FAULT;
  }
  if (!Tic_IsConfigured() || !DiService_IsValid())
  {
    flags |= STATUS_DI_FAULT;
  }

  return flags;
}

/*
 * LAST_PULSE_I_MINMAX_MA packing (protocol doc: "I_min/I_max РІ РѕРґРЅРѕРј
 * СЂРµРіРёСЃС‚СЂРµ", exact packing left implementation-defined): high byte =
 * I_min/10 mA, low byte = I_max/10 mA, each clamped to 0xFF (2550 mA).
 */
static uint16_t ModbusDevice_PackMinMax(uint16_t min_ma, uint16_t max_ma)
{
  uint16_t min_scaled = (uint16_t)(min_ma / 10U);
  uint16_t max_scaled = (uint16_t)(max_ma / 10U);
  if (min_scaled > 0xFFU) { min_scaled = 0xFFU; }
  if (max_scaled > 0xFFU) { max_scaled = 0xFFU; }
  return (uint16_t)((min_scaled << 8) | max_scaled);
}

static bool ModbusDevice_ReadRegister(void *ctx, uint16_t address,
                                      uint16_t *value)
{
  (void)ctx;

  uint32_t snapshot = 0U;
  (void)DiService_GetSnapshot(&snapshot);
  uint32_t changed = DiService_GetChangedMask();

  /* CHAN_DI_MAP_N (0x0140 + (N-1)), N = physical channel 1..24 (PR13). */
  if ((address >= REG_CHAN_DI_MAP_BASE) &&
      (address < (uint16_t)(REG_CHAN_DI_MAP_BASE + MODBUS_CHANNEL_COUNT)))
  {
    uint8_t channel = (uint8_t)((address - REG_CHAN_DI_MAP_BASE) + 1U);
    *value = Config_GetChanDiMap(channel);
    return true;
  }

  switch (address)
  {
    case REG_DEVICE_ID:        *value = MODBUS_DEVICE_ID; return true;
    case REG_HW_VERSION:       *value = MODBUS_HW_VERSION; return true;
    case REG_FW_VERSION:       *value = MODBUS_FW_VERSION; return true;
    case REG_PROTOCOL_VERSION: *value = MODBUS_PROTOCOL_VERSION; return true;
    case REG_SERIAL_HI:        *value = 0U; return true;
    case REG_SERIAL_LO:        *value = 0U; return true;
    case REG_NODE_ADDR:        *value = g_dev.node_address; return true;
    case REG_CHANNEL_COUNT:    *value = MODBUS_CHANNEL_COUNT; return true;
    case REG_DI_COUNT:         *value = MODBUS_DI_COUNT; return true;
    case REG_CAPABILITIES:     *value = MODBUS_CAPABILITIES; return true;
    case REG_UPTIME_HI:
      *value = (uint16_t)(ModbusDevice_UptimeSeconds() >> 16);
      return true;
    case REG_UPTIME_LO:
      *value = (uint16_t)(ModbusDevice_UptimeSeconds() & 0xFFFFU);
      return true;
    case REG_STATUS_FLAGS:     *value = ModbusDevice_StatusFlags(); return true;
    case REG_ACTIVE_CHANNEL:   *value = g_dev.active_channel; return true;
    case REG_LAST_ERROR:       *value = g_dev.last_error; return true;
    case REG_RESERVED_000F:    *value = (uint16_t)Tic_GetConfigFailStage(); return true;

    case REG_OPEN_SEQ: *value = g_dev.last_accepted_seq; return true;
    case REG_OPEN_CHANNEL: *value = g_dev.open_channel; return true;
    case REG_OPEN_STATE: *value = g_dev.open_state; return true;
    case REG_OPEN_RESULT: *value = g_dev.open_result; return true;
    case REG_TESTED_LO: *value = (uint16_t)Diagnostics_GetTestedMask(); return true;
    case REG_TESTED_HI: *value = (uint16_t)(Diagnostics_GetTestedMask() >> 16); return true;
    case REG_TEST_SEQ: *value = g_dev.diag_seq; return true;
    case REG_TEST_RECEIPT_CHANNEL: *value = g_dev.diag_owner_channel; return true;
    case REG_TEST_STATE: *value = g_dev.diag_state; return true;
    case REG_TEST_STATUS: *value = g_dev.diag_status; return true;
    case REG_TEST_CURRENT: *value = g_dev.diag_ma; return true;
    case REG_TEST_BASELINE: *value = g_dev.diag_baseline; return true;
    case REG_TEST_FLAGS: *value = g_dev.diag_flags; return true;
    case REG_TEST_SUBMIT_RESULT: *value = g_dev.diag_submit_result; return true;
    case REG_CONFIG_RESULT: *value = g_dev.config_result; return true;
    case REG_CMD_CHANNEL:      *value = g_dev.cmd_channel; return true;
    case REG_CMD_PULSE_MS:     *value = g_dev.cmd_pulse_ms; return true;
    case REG_CMD_PULSE2_MS:    *value = g_dev.cmd_pulse2_ms; return true;
    case REG_CMD_GAP_MS:       *value = g_dev.cmd_gap_ms; return true;
    case REG_CMD_OPTIONS:      *value = g_dev.cmd_options; return true;
    case REG_CMD_SEQ:          *value = g_dev.cmd_seq; return true;
    case REG_CMD_RESULT:       *value = g_dev.cmd_result; return true;
    case REG_DEFAULT_PULSE_MS: *value = g_dev.default_pulse_ms; return true;
    case REG_MAX_PULSE_MS:     *value = g_dev.max_pulse_ms; return true;
    case REG_LAST_PULSE_TIME:  *value = g_dev.last_pulse_time; return true;
    case REG_LAST_PULSE_FLAGS: *value = g_dev.last_pulse_flags; return true;

    case REG_LAST_PULSE_CURRENT:
    case REG_LAST_PULSE_SAMPLE_COUNT:
    case REG_LAST_PULSE_I_MEAN_MA:
    case REG_LAST_PULSE_I_STDDEV_MA:
    case REG_LAST_PULSE_I_MINMAX_MA:
    case REG_LAST_PULSE_RAW_MEAN:
    case REG_LAST_PULSE_RAW_STDDEV:
    case REG_LAST_PULSE_RAW_MIN:
    case REG_LAST_PULSE_RAW_MAX:
    case REG_LAST_PULSE_RAW_FIRST:
    case REG_LAST_PULSE_RAW_LAST:
    case REG_LAST_PULSE_SAT_COUNT:
    case REG_LAST_PULSE_SETTLE_SKIPS:
    case REG_LAST_PULSE_HIL_SAMPLE_COUNT:
    {
      CurrentSensePulseStats stats;
      Channel_GetLastPulseCurrentStats(&stats);
      switch (address)
      {
        case REG_LAST_PULSE_CURRENT:     *value = stats.i_peak_ma; break;
        case REG_LAST_PULSE_SAMPLE_COUNT:*value = stats.sample_count; break;
        case REG_LAST_PULSE_I_MEAN_MA:   *value = stats.i_mean_ma; break;
        case REG_LAST_PULSE_I_STDDEV_MA: *value = stats.i_stddev_ma; break;
        case REG_LAST_PULSE_RAW_MEAN:    *value = stats.raw_mean; break;
        case REG_LAST_PULSE_RAW_STDDEV:  *value = stats.raw_stddev; break;
        case REG_LAST_PULSE_RAW_MIN:     *value = stats.raw_min; break;
        case REG_LAST_PULSE_RAW_MAX:     *value = stats.raw_max; break;
        case REG_LAST_PULSE_RAW_FIRST:   *value = stats.raw_first; break;
        case REG_LAST_PULSE_RAW_LAST:    *value = stats.raw_last; break;
        case REG_LAST_PULSE_SAT_COUNT:   *value = stats.saturation_count; break;
        case REG_LAST_PULSE_SETTLE_SKIPS:*value = stats.settle_skip_count; break;
        case REG_LAST_PULSE_HIL_SAMPLE_COUNT: *value = stats.sample_count; break;
        case REG_LAST_PULSE_I_MINMAX_MA:
        default:
          *value = ModbusDevice_PackMinMax(stats.i_min_ma, stats.i_peak_ma);
          break;
      }
      return true;
    }

    case REG_DI_STATE_LO:  *value = (uint16_t)(snapshot & 0xFFFFU); return true;
    case REG_DI_STATE_HI:  *value = (uint16_t)((snapshot >> 16) & 0xFFU); return true;
    case REG_DI_CHANGE_LO: *value = (uint16_t)(changed & 0xFFFFU); return true;
    case REG_DI_CHANGE_HI: *value = (uint16_t)((changed >> 16) & 0xFFU); return true;

    case REG_MASTER_FAULT_FLAGS:
      *value = Channel_HasFault() ? 1U : 0U;
      return true;
    case REG_MASTER_CURRENT_MA:
      *value = Channel_GetInstantCurrentMa();
      return true;
    case REG_MASTER_CURRENT_PEAK_MA:
    {
      CurrentSensePulseStats stats;
      Channel_GetLastPulseCurrentStats(&stats);
      *value = stats.i_peak_ma;
      return true;
    }
    case REG_WDG_RESET_COUNT:
      *value = g_dev.watchdog_reset_count;
      return true;
    case REG_LAST_RESET_REASON:
      *value = ResetReason_Get();
      return true;

    case REG_TEST_CHANNEL:
    case REG_DIAG_CMD_CHANNEL:   *value = g_dev.diag_channel; return true;
    case REG_TEST_MS:
    case REG_DIAG_CMD_T_TEST_MS: *value = g_dev.diag_t_test_ms; return true;
    case REG_DIAG_CMD_OPTIONS:   *value = g_dev.diag_options; return true;
    case REG_DIAG_RESULT_STATUS:
      *value = (uint16_t)Diagnostics_GetLastStatus();
      return true;
    case REG_DIAG_RESULT_I_MEASURED_MA:
      *value = Diagnostics_GetLastMeasuredMa();
      return true;
    case REG_DIAG_RESULT_I_BASELINE_MA:
      *value = Diagnostics_GetLastBaselineMa();
      return true;
    case REG_DIAG_RESULT_FLAGS:
      *value = Diagnostics_GetLastFlags();
      return true;
    case REG_DIAG_T_TEST_MAX_MS:
      *value = Diagnostics_GetMaxTestMs();
      return true;

    case REG_DIAG_LOCK_PRESENT_LO:
      *value = (uint16_t)(Diagnostics_GetLockPresentMask() & 0xFFFFU);
      return true;
    case REG_DIAG_LOCK_PRESENT_HI:
      *value = (uint16_t)((Diagnostics_GetLockPresentMask() >> 16) & 0xFFU);
      return true;
    case REG_DIAG_LOCK_FAULT_LO:
      *value = (uint16_t)(Diagnostics_GetLockFaultMask() & 0xFFFFU);
      return true;
    case REG_DIAG_LOCK_FAULT_HI:
      *value = (uint16_t)((Diagnostics_GetLockFaultMask() >> 16) & 0xFFU);
      return true;

    case REG_SERIAL_BAUD_CODE:    *value = Config_GetBaudCode(); return true;
    case REG_MODBUS_PARITY_MODE:  *value = Config_GetParityMode(); return true;
    case REG_NODE_OPTIONS:        *value = Config_GetNodeOptions(); return true;
    /* Write-only trigger registers: always read back as 0. */
    case REG_SAVE_CONFIG_KEY:     *value = 0U; return true;
    case REG_RESET_KEY:           *value = 0U; return true;
    case REG_FACTORY_DEFAULT_KEY: *value = 0U; return true;
    case REG_CONFIG_CRC:          *value = Config_GetCrc(); return true;

    case REG_DI_VERIFY_WINDOW_MS:   *value = Config_GetDiVerifyWindowMs(); return true;
    case REG_DI_MISSING_STREAK_MAX: *value = Config_GetDiMissingStreakMax(); return true;
    case REG_DI_MISSING_TOTAL_MAX:  *value = Config_GetDiMissingTotalMax(); return true;

    default:
      return false;
  }
}

static uint8_t ModbusDevice_ValidateWrite(void *ctx, uint16_t address, uint16_t value)
{
  (void)ctx;
  bool valid;
  if (address >= REG_CHAN_DI_MAP_BASE && address < REG_CHAN_DI_MAP_BASE + MODBUS_CHANNEL_COUNT)
  {
    valid = value <= MODBUS_DI_COUNT;
  }
  else
  {
    switch (address)
    {
      case REG_TEST_CHANNEL:
      case REG_DIAG_CMD_CHANNEL: valid = value <= MODBUS_CHANNEL_COUNT; break;
      case REG_CMD_OPTIONS: valid = (value & ~7U) == 0U; break;
      case REG_DIAG_CMD_OPTIONS: valid = (value & ~7U) == 0U; break;
      case REG_DEFAULT_PULSE_MS: valid = value >= MODBUS_MIN_PULSE_MS && value <= MODBUS_MAX_PULSE_MS; break;
      case REG_MAX_PULSE_MS: valid = value >= MODBUS_MIN_PULSE_MS; break;
      case REG_SERIAL_BAUD_CODE: valid = value == CONFIG_BAUD_CODE_115200; break;
      case REG_MODBUS_PARITY_MODE: valid = value == 0; break;
      case REG_DI_VERIFY_WINDOW_MS: valid = value <= CONFIG_DI_VERIFY_WINDOW_MAX_MS; break;
      case REG_CMD_CHANNEL: case REG_CMD_PULSE_MS: case REG_CMD_PULSE2_MS:
      case REG_CMD_GAP_MS: case REG_CMD_SEQ: case REG_TEST_MS: case REG_DIAG_CMD_T_TEST_MS:
      case REG_NODE_OPTIONS: case REG_SAVE_CONFIG_KEY: case REG_RESET_KEY:
      case REG_FACTORY_DEFAULT_KEY: case REG_DI_MISSING_STREAK_MAX:
      case REG_DI_MISSING_TOTAL_MAX: case REG_TEST_SEQ: return 0U;
      default: return MODBUS_EXC_ILLEGAL_ADDRESS;
    }
  }
  return valid ? 0U : MODBUS_EXC_ILLEGAL_VALUE;
}

static uint8_t ModbusDevice_WriteRegister(void *ctx, uint16_t address,
                                          uint16_t value)
{
  (void)ctx;

  /* CHAN_DI_MAP_N (0x0140 + (N-1)), N = physical channel 1..24 (PR13). */
  if ((address >= REG_CHAN_DI_MAP_BASE) &&
      (address < (uint16_t)(REG_CHAN_DI_MAP_BASE + MODBUS_CHANNEL_COUNT)))
  {
    uint8_t channel = (uint8_t)((address - REG_CHAN_DI_MAP_BASE) + 1U);
    if (!Config_SetChanDiMap(channel, value))
    {
      return MODBUS_EXC_ILLEGAL_VALUE;
    }
    return 0U;
  }

  switch (address)
  {
    case REG_TEST_SEQ:
      g_dev.requested_diag_seq = value;
      g_dev.diag_submit = true;
      /* Keep the last receipt intact until the new request is accepted. */
      return 0U;
    case REG_CMD_CHANNEL:
      g_dev.cmd_channel = value;
      return 0U;
    case REG_CMD_PULSE_MS:
      g_dev.cmd_pulse_ms = value;
      return 0U;
    case REG_CMD_PULSE2_MS:
      g_dev.cmd_pulse2_ms = value; /* single-pulse build: stored, not fired */
      return 0U;
    case REG_CMD_GAP_MS:
      g_dev.cmd_gap_ms = value;
      return 0U;
    case REG_CMD_OPTIONS:
      g_dev.cmd_options = value;
      return 0U;
    case REG_CMD_SEQ:
      g_dev.cmd_seq = value;
      return 0U;
    case REG_DEFAULT_PULSE_MS:
      if ((value < MODBUS_MIN_PULSE_MS) || (value > MODBUS_MAX_PULSE_MS))
      {
        return MODBUS_EXC_ILLEGAL_VALUE;
      }
      g_dev.default_pulse_ms = value;
      (void)Config_SetDefaultPulseMs(value);
      return 0U;
    case REG_MAX_PULSE_MS:
      /* A protocol write can never raise the ceiling above the compile-time
       * application maximum (AGENTS.md В§17). */
      if (value > MODBUS_MAX_PULSE_MS)
      {
        value = MODBUS_MAX_PULSE_MS;
      }
      if (value < MODBUS_MIN_PULSE_MS)
      {
        return MODBUS_EXC_ILLEGAL_VALUE;
      }
      g_dev.max_pulse_ms = value;
      (void)Config_SetMaxPulseMs(value);
      return 0U;

    case REG_TEST_CHANNEL:
    case REG_DIAG_CMD_CHANNEL:
      g_dev.diag_channel = value;
      return 0U;
    case REG_TEST_MS:
    case REG_DIAG_CMD_T_TEST_MS:
      /* Clamped inside channel_diagnostics.c; the compile-time ceiling
       * (DIAG_T_TEST_MAX_MS) can never be raised by a protocol write. */
      g_dev.diag_t_test_ms = value;
      return 0U;
    case REG_DIAG_CMD_OPTIONS:
      g_dev.diag_options = value;
      return 0U;

    case REG_SERIAL_BAUD_CODE:
      if (!Config_SetBaudCode(value))
      {
        return MODBUS_EXC_ILLEGAL_VALUE;
      }
      return 0U;
    case REG_MODBUS_PARITY_MODE:
      if (!Config_SetParityMode(value))
      {
        return MODBUS_EXC_ILLEGAL_VALUE;
      }
      return 0U;
    case REG_NODE_OPTIONS:
      (void)Config_SetNodeOptions(value);
      return 0U;
    /* Staged; acted on once in ModbusDevice_CommitWrite(). */
    case REG_SAVE_CONFIG_KEY:
      g_dev.save_config_key = value;
      return 0U;
    case REG_RESET_KEY:
      g_dev.reset_key = value;
      return 0U;
    case REG_FACTORY_DEFAULT_KEY:
      g_dev.factory_default_key = value;
      return 0U;

    case REG_DI_VERIFY_WINDOW_MS:
      if (!Config_SetDiVerifyWindowMs(value))
      {
        return MODBUS_EXC_ILLEGAL_VALUE;
      }
      return 0U;
    case REG_DI_MISSING_STREAK_MAX:
      (void)Config_SetDiMissingStreakMax(value);
      return 0U;
    case REG_DI_MISSING_TOTAL_MAX:
      (void)Config_SetDiMissingTotalMax(value);
      return 0U;

    default:
      /* Read-only or unimplemented address. */
      return MODBUS_EXC_ILLEGAL_ADDRESS;
  }
}

static void ModbusDevice_StartPulse(void)
{
  uint16_t channel = g_dev.cmd_channel;
  uint16_t duration = (g_dev.cmd_options & CMD_OPT_USE_DEFAULTS)
                          ? g_dev.default_pulse_ms
                          : g_dev.cmd_pulse_ms;

  if (duration > g_dev.max_pulse_ms)
  {
    g_dev.cmd_result = MODBUS_RESULT_OVER_MAX;
    g_dev.last_error = MODBUS_RESULT_OVER_MAX;
    return;
  }
  if (duration < MODBUS_MIN_PULSE_MS)
  {
    duration = MODBUS_MIN_PULSE_MS;
  }
  if ((channel < 1U) || (channel > MODBUS_CHANNEL_COUNT))
  {
    g_dev.cmd_result = MODBUS_RESULT_BAD_CHANNEL;
    g_dev.last_error = MODBUS_RESULT_BAD_CHANNEL;
    return;
  }

  ChannelResult result = Channel_Start((uint8_t)channel, duration);
  switch (result)
  {
    case CHANNEL_OK:
      g_dev.active_channel = channel;
      g_dev.last_pulse_time = duration;
      g_dev.last_pulse_flags = PULSE_FLAG_STARTED;
      g_dev.cmd_result = MODBUS_RESULT_OK;
      break;
    case CHANNEL_BUSY:
      g_dev.cmd_result = MODBUS_RESULT_BUSY;
      break;
    case CHANNEL_BAD_CHANNEL:
      g_dev.cmd_result = MODBUS_RESULT_BAD_CHANNEL;
      break;
    case CHANNEL_FAULT_ACTIVE:
    default:
      g_dev.cmd_result = MODBUS_RESULT_FAULT;
      g_dev.last_pulse_flags |= PULSE_FLAG_FAULT;
      break;
  }
  g_dev.last_error = g_dev.cmd_result;
}

static void ModbusDevice_CommitWrite(void *ctx)
{
  (void)ctx;

  uint16_t options = g_dev.cmd_options;

  /* Abort takes priority and is always honoured (idempotent). */
  if ((options & CMD_OPT_ABORT) != 0U)
  {
    if (g_dev.diag_state == RECEIPT_RUNNING) { g_dev.diag_state = RECEIPT_CANCELLED; }
    LocalTest_Cancel();
    Diagnostics_Cancel();
    Channel_Abort();
    g_dev.cmd_result = MODBUS_RESULT_OK;
    g_dev.last_error = MODBUS_RESULT_OK;
    g_dev.last_pulse_flags |= PULSE_FLAG_ABORTED;
    if (g_dev.open_state == RECEIPT_RUNNING) { g_dev.open_state = RECEIPT_CANCELLED; }
    g_dev.cmd_options &= (uint16_t)~(CMD_OPT_START | CMD_OPT_ABORT);
  }
  else if ((options & CMD_OPT_START) != 0U)
  {
    /* Token dedup: a retransmitted identical frame must not re-fire a pulse. */
    if (g_dev.seq_valid && (g_dev.cmd_seq == g_dev.last_accepted_seq))
    {
      g_dev.cmd_result = (g_dev.open_channel == g_dev.cmd_channel &&
                          g_dev.open_duration == g_dev.cmd_pulse_ms &&
                          g_dev.open_options == options) ? g_dev.open_result : MODBUS_RESULT_SEQ_CONFLICT;
      g_dev.cmd_options &= (uint16_t)~CMD_OPT_START;
    }
    else if (g_dev.open_state == RECEIPT_RUNNING || LocalTest_IsBusy() || Diagnostics_IsBusy() || Channel_GetState() != CHANNEL_STATE_SAFE)
    {
      g_dev.cmd_result = Channel_HasFault() ? MODBUS_RESULT_FAULT : MODBUS_RESULT_BUSY;
      g_dev.cmd_options &= (uint16_t)~CMD_OPT_START;
    }
    else
    {
      g_dev.last_accepted_seq = g_dev.cmd_seq;
      g_dev.seq_valid = true;
      g_dev.open_channel = g_dev.cmd_channel;
      g_dev.open_duration = g_dev.cmd_pulse_ms;
      g_dev.open_options = options;
      ModbusDevice_StartPulse();
      g_dev.open_result = g_dev.cmd_result;
      g_dev.open_state = g_dev.cmd_result == MODBUS_RESULT_OK ? RECEIPT_RUNNING : RECEIPT_FAILED;
      g_dev.cmd_options &= (uint16_t)~CMD_OPT_START;
    }
  }

  /* Legacy triggers and the sequenced single-channel diagnostic share one scheduler. */
  uint16_t diag_options = g_dev.diag_options;
  if (g_dev.diag_submit || diag_options != 0U)
  {
    bool tracked = g_dev.diag_submit;
    g_dev.diag_submit = false;
    uint16_t channel = g_dev.diag_channel;
    uint16_t duration = g_dev.diag_t_test_ms;
    if (tracked && g_dev.diag_seq_valid && g_dev.requested_diag_seq == g_dev.diag_seq)
    {
      g_dev.diag_submit_result = channel == g_dev.diag_owner_channel &&
                                 duration == g_dev.diag_duration ? MODBUS_RESULT_OK : MODBUS_RESULT_SEQ_CONFLICT;
    }
    else if (((diag_options & DIAG_OPT_SWEEP_ALL) == 0U || (diag_options & DIAG_OPT_CALIBRATE) != 0U) && channel == 0U)
    {
      g_dev.diag_submit_result = MODBUS_RESULT_BAD_CHANNEL;
    }
    else if (LocalTest_IsBusy() || Diagnostics_IsBusy() || Channel_GetState() != CHANNEL_STATE_SAFE)
    {
      g_dev.diag_submit_result = Channel_HasFault() ? MODBUS_RESULT_FAULT : MODBUS_RESULT_BUSY;
    }
    else
    {
      bool accepted;
      if (diag_options & DIAG_OPT_CALIBRATE) { accepted = Diagnostics_StartCalibrate((uint8_t)channel, duration); }
      else if (diag_options & DIAG_OPT_SWEEP_ALL) { accepted = Diagnostics_StartSweep(duration); }
      else { accepted = Diagnostics_StartTest((uint8_t)channel, duration); }
      g_dev.diag_submit_result = accepted ? MODBUS_RESULT_OK : MODBUS_RESULT_FAULT;
      if (tracked && accepted)
      {
        g_dev.diag_seq_valid = true;
        g_dev.diag_seq = g_dev.requested_diag_seq;
        g_dev.diag_owner_channel = channel;
        g_dev.diag_duration = duration;
        g_dev.diag_state = RECEIPT_RUNNING;
        g_dev.diag_status = g_dev.diag_ma = g_dev.diag_baseline = g_dev.diag_flags = 0U;
      }
    }
  }
  g_dev.diag_options &= (uint16_t)~(DIAG_OPT_START | DIAG_OPT_SWEEP_ALL | DIAG_OPT_CALIBRATE);

  /*
   * Configuration/service key registers (plan Р­С‚Р°Рї 17 / PR13). Save and
   * factory-reset are processed here (in the same order they were written);
   * the soft reset key is handled last since it never returns.
   */
  if (g_dev.save_config_key == CONFIG_SAVE_KEY)
  {
    g_dev.config_result = Config_Save() ? 1U : 2U;
    g_dev.save_config_key = 0U;
  }
  if (g_dev.factory_default_key == CONFIG_FACTORY_DEFAULT_KEY)
  {
    g_dev.config_result = Config_FactoryReset() ? 1U : 2U;
    g_dev.factory_default_key = 0U;
    /* Re-seed the live pulse-duration defaults from the freshly-reset config. */
    g_dev.default_pulse_ms = Config_GetDefaultPulseMs();
    g_dev.max_pulse_ms = Config_GetMaxPulseMs();
  }
  if (g_dev.reset_key == CONFIG_RESET_KEY)
  {
    g_dev.reset_key = 0U;
    /* Unconditional safe-state before a software reset (AGENTS.md В§4/В§13),
     * independent of whatever state the channel service is currently in. */
    Outputs_EmergencyOff();
    HAL_NVIC_SystemReset(); /* never returns */
  }
}

void ModbusDevice_Init(uint8_t node_address)
{
  for (uint32_t i = 0U; i < sizeof(g_dev); i++)
  {
    ((uint8_t *)&g_dev)[i] = 0U;
  }

  g_dev.node_address = node_address;
  /* Seed the live pulse-duration defaults/ceiling from the configuration
   * record (plan Р­С‚Р°Рї 17 / PR13); Config_Get*() always returns a safe value
   * even when no validated record was found (Config_IsValid() == false). */
  g_dev.default_pulse_ms = Config_GetDefaultPulseMs();
  g_dev.max_pulse_ms = Config_GetMaxPulseMs();
  g_dev.cmd_channel = 0U;
  g_dev.cmd_pulse_ms = g_dev.default_pulse_ms;
  g_dev.seq_valid = false;
  g_dev.diag_t_test_ms = DIAG_T_TEST_DEFAULT_MS;

  if (ResetReason_WasWatchdog())
  {
    /* RAM-only for now; persistent counting across resets would need its own
     * config-record field, deliberately not added in this PR. */
    g_dev.watchdog_reset_count = 1U;
  }

  g_iface.node_address = node_address;
  g_iface.read_register = ModbusDevice_ReadRegister;
  g_iface.validate_write = ModbusDevice_ValidateWrite;
  g_iface.write_register = ModbusDevice_WriteRegister;
  g_iface.commit_write = ModbusDevice_CommitWrite;
  g_iface.ctx = NULL;
}

void ModbusDevice_Poll(void)
{
  static uint8_t request[256];
  static uint8_t response[256];
  uint16_t request_len = 0U;

  if (!Rs485Transport_IsReady())
  {
    return;
  }

  if (g_dev.diag_state == RECEIPT_RUNNING && !Diagnostics_IsBusy())
  {
    g_dev.diag_status = Diagnostics_GetLastStatus();
    g_dev.diag_ma = Diagnostics_GetLastMeasuredMa();
    g_dev.diag_baseline = Diagnostics_GetLastBaselineMa();
    g_dev.diag_flags = Diagnostics_GetLastFlags();
    g_dev.diag_state = RECEIPT_COMPLETE;
  }
  if (g_dev.open_state == RECEIPT_RUNNING)
  {
    if (Channel_HasFault()) { g_dev.open_state = RECEIPT_FAILED; g_dev.last_pulse_flags |= PULSE_FLAG_FAULT; }
    else if (Channel_GetState() == CHANNEL_STATE_SAFE)
    {
      CurrentSensePulseStats stats;
      Channel_GetLastPulseCurrentStats(&stats);
      g_dev.open_state = stats.saturated ? RECEIPT_FAILED : RECEIPT_COMPLETE;
      if (stats.saturated) { g_dev.last_pulse_flags |= PULSE_FLAG_FAULT; }
    }
  }
  /* Keep ACTIVE_CHANNEL consistent with the live state machine. */
  if (Channel_GetState() == CHANNEL_STATE_SAFE || Channel_HasFault())
  {
    g_dev.active_channel = 0U;
  }

  if (!Rs485Transport_ReceiveFrame(request, sizeof(request), &request_len))
  {
    return;
  }

  /* Surface a protocol CRC error for a frame addressed to us (the transport
   * only counts UART-level errors). */
  if ((request_len >= 4U) && (request[0] == g_dev.node_address))
  {
    uint16_t received = (uint16_t)(request[request_len - 2U] |
                                   ((uint16_t)request[request_len - 1U] << 8));
    if (received != Crc16_Modbus(request, (uint16_t)(request_len - 2U)))
    {
      Rs485Transport_ReportCrcError();
    }
  }

  uint16_t response_len = Modbus_ProcessFrame(&g_iface, request, request_len,
                                              response, sizeof(response));
  if (response_len > 0U)
  {
    (void)Rs485Transport_Send(response, response_len);
  }
}

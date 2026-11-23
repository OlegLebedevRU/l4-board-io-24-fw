#include "config_store.h"

#include "app_config.h"
#include "channel_map.h"
#include "channel_output.h"
#include "crc16.h"

#include "stm32g0xx_hal.h"

#include <stddef.h>
#include <string.h>

/*
 * Record layout. Flash programming on STM32G0 is only possible in 64-bit
 * (double-word) units, so the record is explicitly padded (reserved[3]) to a
 * multiple of 8 bytes: 4 + 2*14 + 2*24 (chan_di_map) + 2*3 (reserved) + 2
 * (crc16) = 88 bytes.
 */
typedef struct
{
  uint32_t magic;
  uint16_t version;
  uint16_t length;

  uint16_t baud_code;
  uint16_t parity_mode;
  uint16_t node_options;

  uint16_t default_pulse_ms;
  uint16_t default_pulse2_ms;
  uint16_t default_gap_ms;
  uint16_t max_pulse_ms;
  uint16_t min_break_ms;

  uint16_t di_debounce_ms;
  uint16_t di_verify_window_ms;
  uint16_t di_missing_streak_max;
  uint16_t di_missing_total_max;

  uint16_t chan_di_map[CONFIG_CHANNEL_MAP_COUNT];

  uint16_t reserved[3]; /* future fields; always zeroed by ApplyDefaults() */
  uint16_t crc16;       /* CRC16-Modbus over every byte above (offset 0..85) */
} AppConfigRecord;

static AppConfigRecord working;
static bool     config_valid = false;
static bool     config_dirty = false;
static bool     has_saved_once = false;
static uint32_t last_save_tick_ms = 0U;

static uint16_t ComputeCrc(const AppConfigRecord *rec)
{
  return Crc16_Modbus((const uint8_t *)rec, (uint16_t)offsetof(AppConfigRecord, crc16));
}

static void ApplyDefaults(void)
{
  memset(&working, 0, sizeof(working));

  working.magic = CONFIG_MAGIC;
  working.version = CONFIG_VERSION;
  working.length = (uint16_t)sizeof(AppConfigRecord);

  working.baud_code = CONFIG_BAUD_CODE_115200;
  working.parity_mode = 0U;
  working.node_options = 0U;

  working.default_pulse_ms = MODBUS_DEFAULT_PULSE_MS;
  working.default_pulse2_ms = 0U;
  working.default_gap_ms = 0U;
  working.max_pulse_ms = MODBUS_MAX_PULSE_MS;
  working.min_break_ms = BREAK_BEFORE_MAKE_MS;

  working.di_debounce_ms = CONFIG_DI_DEBOUNCE_DEFAULT_MS;
  working.di_verify_window_ms = CONFIG_DI_VERIFY_WINDOW_DEFAULT_MS;
  working.di_missing_streak_max = CONFIG_DI_MISSING_STREAK_DEFAULT;
  working.di_missing_total_max = CONFIG_DI_MISSING_TOTAL_DEFAULT;

  for (uint32_t i = 0U; i < CONFIG_CHANNEL_MAP_COUNT; i++)
  {
    working.chan_di_map[i] = 0U; /* no mapping */
  }

  working.crc16 = ComputeCrc(&working);
}

static bool ValidateRecord(const AppConfigRecord *rec)
{
  if (rec->magic != CONFIG_MAGIC)
  {
    return false;
  }
  if (rec->version != CONFIG_VERSION)
  {
    return false;
  }
  if (rec->length != (uint16_t)sizeof(AppConfigRecord))
  {
    return false;
  }
  if (rec->crc16 != ComputeCrc(rec))
  {
    return false;
  }
  return true;
}

void Config_Init(void)
{
  const AppConfigRecord *stored = (const AppConfigRecord *)(const void *)CONFIG_FLASH_ADDR;

  has_saved_once = false;
  last_save_tick_ms = 0U;
  config_dirty = false;

  if (ValidateRecord(stored))
  {
    memcpy(&working, stored, sizeof(working));
    config_valid = true;
    has_saved_once = true; /* a valid record already exists in flash */
  }
  else
  {
    ApplyDefaults();
    config_valid = false;
  }

  if (working.baud_code != CONFIG_BAUD_CODE_115200)
  {
    working.baud_code = CONFIG_BAUD_CODE_115200;
    config_dirty = true;
  }

  /* Defensive clamp: a stored ceiling can never exceed the compile-time hard
   * limit, even if magic/CRC happened to validate against a stale build
   * with a larger MODBUS_MAX_PULSE_MS (AGENTS.md §17). */
  if (working.max_pulse_ms > MODBUS_MAX_PULSE_MS)
  {
    working.max_pulse_ms = MODBUS_MAX_PULSE_MS;
  }
}

bool Config_IsValid(void)
{
  return config_valid;
}

bool Config_IsDirty(void)
{
  return config_dirty;
}

uint16_t Config_GetCrc(void)
{
  return working.crc16;
}

/* ------------------------------------------------------------------------- */
/* Flash program/erase                                                       */
/* ------------------------------------------------------------------------- */

static bool FlashWriteRecord(void)
{
  FLASH_EraseInitTypeDef erase = {0};
  uint32_t page_error = 0U;
  bool ok = true;

  working.crc16 = ComputeCrc(&working);

  if (HAL_FLASH_Unlock() != HAL_OK)
  {
    return false;
  }

  /* The G0 HAL erase/program path clears and checks the SR error flags
   * internally (FLASH_WaitForLastOperation); no manual pre-clear needed. */
  erase.TypeErase = FLASH_TYPEERASE_PAGES;
  erase.Banks = FLASH_BANK_1;
  erase.Page = CONFIG_FLASH_PAGE;
  erase.NbPages = 1U;

  if (HAL_FLASHEx_Erase(&erase, &page_error) != HAL_OK)
  {
    HAL_FLASH_Lock();
    return false;
  }

  const uint64_t *src = (const uint64_t *)(const void *)&working;
  uint32_t doublewords = (uint32_t)(sizeof(working) / sizeof(uint64_t));
  uint32_t addr = CONFIG_FLASH_ADDR;

  for (uint32_t i = 0U; i < doublewords; i++)
  {
    if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, addr, src[i]) != HAL_OK)
    {
      ok = false;
      break;
    }
    addr += 8U;
  }

  HAL_FLASH_Lock();
  return ok;
}

bool Config_Save(void)
{
  uint32_t now = HAL_GetTick();

  /*
   * Never let a multi-millisecond flash erase/program stall overlap the
   * power path: refuse outright unless the channel service is fully idle.
   * This also keeps Config_Save() from ever blocking the independent
   * hard-timeout timer's ability to be serviced by the running application.
   */
  if (Channel_GetState() != CHANNEL_STATE_SAFE)
  {
    return false;
  }

  if (has_saved_once && ((now - last_save_tick_ms) < CONFIG_SAVE_MIN_INTERVAL_MS))
  {
    return false;
  }

  if (!FlashWriteRecord())
  {
    return false;
  }

  config_valid = true;
  config_dirty = false;
  has_saved_once = true;
  last_save_tick_ms = now;
  return true;
}

bool Config_FactoryReset(void)
{
  ApplyDefaults();
  config_valid = false; /* not yet confirmed written */
  config_dirty = true;

  /* Bypass the save rate-limit exactly once for an explicit factory reset. */
  has_saved_once = false;
  last_save_tick_ms = 0U;

  return Config_Save();
}

/* ------------------------------------------------------------------------- */
/* Getters                                                                    */
/* ------------------------------------------------------------------------- */

uint16_t Config_GetBaudCode(void)          { return working.baud_code; }
uint16_t Config_GetParityMode(void)        { return working.parity_mode; }
uint16_t Config_GetNodeOptions(void)       { return working.node_options; }
uint16_t Config_GetDefaultPulseMs(void)    { return working.default_pulse_ms; }
uint16_t Config_GetDefaultPulse2Ms(void)   { return working.default_pulse2_ms; }
uint16_t Config_GetDefaultGapMs(void)      { return working.default_gap_ms; }
uint16_t Config_GetMaxPulseMs(void)        { return working.max_pulse_ms; }
uint16_t Config_GetMinBreakMs(void)        { return working.min_break_ms; }
uint16_t Config_GetDiDebounceMs(void)      { return working.di_debounce_ms; }
uint16_t Config_GetDiVerifyWindowMs(void)  { return working.di_verify_window_ms; }
uint16_t Config_GetDiMissingStreakMax(void) { return working.di_missing_streak_max; }
uint16_t Config_GetDiMissingTotalMax(void)  { return working.di_missing_total_max; }

uint16_t Config_GetChanDiMap(uint8_t physical_channel)
{
  if ((physical_channel < CHANNEL_PHYSICAL_MIN) || (physical_channel > CHANNEL_PHYSICAL_MAX))
  {
    return 0U;
  }
  return working.chan_di_map[physical_channel - 1U];
}

/* ------------------------------------------------------------------------- */
/* Setters                                                                    */
/* ------------------------------------------------------------------------- */

bool Config_SetBaudCode(uint16_t baud_code)
{
  if (baud_code != CONFIG_BAUD_CODE_115200)
  {
    return false;
  }
  working.baud_code = baud_code;
  config_dirty = true;
  return true;
}

bool Config_SetParityMode(uint16_t parity_mode)
{
  if (parity_mode != 0U) /* only 8N1 supported by the current build */
  {
    return false;
  }
  working.parity_mode = parity_mode;
  config_dirty = true;
  return true;
}

bool Config_SetNodeOptions(uint16_t node_options)
{
  working.node_options = node_options; /* generic bitfield, no range to check */
  config_dirty = true;
  return true;
}

bool Config_SetDefaultPulseMs(uint16_t pulse_ms)
{
  if ((pulse_ms < MODBUS_MIN_PULSE_MS) || (pulse_ms > MODBUS_MAX_PULSE_MS))
  {
    return false;
  }
  working.default_pulse_ms = pulse_ms;
  config_dirty = true;
  return true;
}

bool Config_SetDefaultPulse2Ms(uint16_t pulse_ms)
{
  if (pulse_ms > MODBUS_MAX_PULSE_MS)
  {
    return false;
  }
  working.default_pulse2_ms = pulse_ms;
  config_dirty = true;
  return true;
}

bool Config_SetDefaultGapMs(uint16_t gap_ms)
{
  if (gap_ms > HARD_SAFETY_LIMIT_MS)
  {
    return false;
  }
  working.default_gap_ms = gap_ms;
  config_dirty = true;
  return true;
}

bool Config_SetMaxPulseMs(uint16_t max_pulse_ms)
{
  /* Never raise the ceiling above the compile-time application maximum
   * (AGENTS.md §17), mirroring modbus_device.c's own REG_MAX_PULSE_MS clamp. */
  if (max_pulse_ms > MODBUS_MAX_PULSE_MS)
  {
    max_pulse_ms = MODBUS_MAX_PULSE_MS;
  }
  if (max_pulse_ms < MODBUS_MIN_PULSE_MS)
  {
    return false;
  }
  working.max_pulse_ms = max_pulse_ms;
  config_dirty = true;
  return true;
}

bool Config_SetMinBreakMs(uint16_t break_ms)
{
  if ((break_ms < 1U) || (break_ms > 10U)) /* AGENTS.md §7 hardware range */
  {
    return false;
  }
  working.min_break_ms = break_ms;
  config_dirty = true;
  return true;
}

bool Config_SetDiDebounceMs(uint16_t debounce_ms)
{
  if ((debounce_ms < CONFIG_DI_DEBOUNCE_MIN_MS) || (debounce_ms > CONFIG_DI_DEBOUNCE_MAX_MS))
  {
    return false;
  }
  working.di_debounce_ms = debounce_ms;
  config_dirty = true;
  return true;
}

bool Config_SetDiVerifyWindowMs(uint16_t window_ms)
{
  if (window_ms > CONFIG_DI_VERIFY_WINDOW_MAX_MS)
  {
    return false;
  }
  working.di_verify_window_ms = window_ms;
  config_dirty = true;
  return true;
}

bool Config_SetDiMissingStreakMax(uint16_t streak)
{
  working.di_missing_streak_max = streak;
  config_dirty = true;
  return true;
}

bool Config_SetDiMissingTotalMax(uint16_t total)
{
  working.di_missing_total_max = total;
  config_dirty = true;
  return true;
}

bool Config_SetChanDiMap(uint8_t physical_channel, uint16_t di_channel)
{
  if ((physical_channel < CHANNEL_PHYSICAL_MIN) || (physical_channel > CHANNEL_PHYSICAL_MAX))
  {
    return false;
  }
  if (di_channel > MODBUS_DI_COUNT) /* 0 = no mapping, 1..24 = valid DI */
  {
    return false;
  }
  working.chan_di_map[physical_channel - 1U] = di_channel;
  config_dirty = true;
  return true;
}

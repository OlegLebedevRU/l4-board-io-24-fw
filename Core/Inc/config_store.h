#ifndef CONFIG_STORE_H
#define CONFIG_STORE_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Versioned configuration storage (plan Этап 17 / PR13).
 *
 * A single record (magic + version + length + payload + CRC16 trailer) is
 * held in the last flash page, reserved for this purpose in
 * STM32G071K8UX_FLASH.ld. Config_Init() validates the stored record at boot;
 * on any mismatch (magic/version/length/CRC, or simply erased flash) the RAM
 * working copy falls back to compile-time safe defaults and Config_IsValid()
 * reports false until the next successful Config_Save().
 *
 * Not every stored field is wired into runtime behaviour yet - see the
 * per-getter comments below and docs/agent-workflow-notes.md (PR13 note) for
 * which settings are "live" versus stored/validated for a future PR.
 */

#define CONFIG_CHANNEL_MAP_COUNT (24U)

/* Load from flash (or apply safe defaults on any validation failure). Must
 * be called once, early in startup, before ModbusDevice_Init() (which seeds
 * its working pulse-duration registers from this module) and before any
 * channel pulse can occur. Never activates a channel itself. */
void Config_Init(void);

/* true if the RAM working copy came from a record that passed validation
 * (magic/version/length/CRC16). false means safe compile-time defaults are
 * in effect (fresh/erased/corrupted flash). */
bool Config_IsValid(void);

/* true if any setter changed the RAM working copy since the last successful
 * Config_Save(). */
bool Config_IsDirty(void);

/*
 * Persist the current RAM working copy to flash (page erase + double-word
 * program). Refuses (returns false, no flash operation attempted) if:
 *   - a channel pulse might be in progress (Channel_GetState() !=
 *     CHANNEL_STATE_SAFE) - a multi-millisecond flash stall must never
 *     overlap the power path;
 *   - called again before CONFIG_SAVE_MIN_INTERVAL_MS has elapsed since the
 *     previous save (flash-wear / write-amplification guard).
 * Must never be called from an ISR.
 */
bool Config_Save(void);

/* Reset the RAM working copy to compile-time safe defaults and persist it
 * immediately, bypassing the save rate limit once. Returns the result of the
 * underlying Config_Save() (false if a pulse was in progress). */
bool Config_FactoryReset(void);

/* CRC16 of the record currently held in RAM (loaded or defaulted). */
uint16_t Config_GetCrc(void);

/* --- Getters: always return a safe value, even when Config_IsValid() is
 * false (the RAM copy holds compile-time defaults in that case). --------- */

/* Stored only; MX_USART1_UART_Init() does not yet consult this at boot
 * (changing it live would require reordering generated init code - a
 * deliberate follow-up task, not done here). */
uint16_t Config_GetBaudCode(void);
uint16_t Config_GetParityMode(void);
uint16_t Config_GetNodeOptions(void);

/* Live: seeds ModbusDevice's default/max pulse duration at Init() and is
 * re-synced on every REG_DEFAULT_PULSE_MS / REG_MAX_PULSE_MS write. */
uint16_t Config_GetDefaultPulseMs(void);
uint16_t Config_GetDefaultPulse2Ms(void); /* stored only (single-pulse build) */
uint16_t Config_GetDefaultGapMs(void);    /* stored only (single-pulse build) */
uint16_t Config_GetMaxPulseMs(void);

/* Stored only: channel_output.c still uses the compile-time
 * BREAK_BEFORE_MAKE_MS/FLYBACK_BLANKING_MS constants directly. Wiring a
 * configurable override into that safety-timing path is a deliberate
 * follow-up, not part of this PR (AGENTS.md §22). */
uint16_t Config_GetMinBreakMs(void);

/* Stored only: di_service.c does not yet implement its own debounce/verify
 * stage (TIC-side debounce is out of this module's scope). */
uint16_t Config_GetDiDebounceMs(void);
uint16_t Config_GetDiVerifyWindowMs(void);
uint16_t Config_GetDiMissingStreakMax(void);
uint16_t Config_GetDiMissingTotalMax(void);

/* Live: backs Modbus registers 0x0140.. (CHAN_DI_MAP_N). physical_channel is
 * 1..24; returns 0 (no mapping) for an out-of-range input. */
uint16_t Config_GetChanDiMap(uint8_t physical_channel);

/* --- Setters: validate range, update the RAM copy and mark it dirty.
 * Return false (no change made) for an out-of-range value. A compile-time
 * hard limit can never be raised through these setters (AGENTS.md §17). --- */
bool Config_SetBaudCode(uint16_t baud_code);
bool Config_SetParityMode(uint16_t parity_mode);
bool Config_SetNodeOptions(uint16_t node_options);
bool Config_SetDefaultPulseMs(uint16_t pulse_ms);
bool Config_SetDefaultPulse2Ms(uint16_t pulse_ms);
bool Config_SetDefaultGapMs(uint16_t gap_ms);
bool Config_SetMaxPulseMs(uint16_t max_pulse_ms);
bool Config_SetMinBreakMs(uint16_t break_ms);
bool Config_SetDiDebounceMs(uint16_t debounce_ms);
bool Config_SetDiVerifyWindowMs(uint16_t window_ms);
bool Config_SetDiMissingStreakMax(uint16_t streak);
bool Config_SetDiMissingTotalMax(uint16_t total);
bool Config_SetChanDiMap(uint8_t physical_channel, uint16_t di_channel);

#endif /* CONFIG_STORE_H */

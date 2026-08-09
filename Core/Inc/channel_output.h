#ifndef CHANNEL_OUTPUT_H
#define CHANNEL_OUTPUT_H

#include <stdbool.h>
#include <stdint.h>

#include "current_sense.h"

/* Non-blocking channel pulse state machine. */
typedef enum
{
  CHANNEL_STATE_SAFE = 0,
  CHANNEL_STATE_BREAK_BEFORE_MAKE,
  CHANNEL_STATE_DIAG_SETTLE, /* DIAG_EN asserted, MASTER_SW_EN not yet on: lets
                              * the PA15->DIAG_EN 10k/100k divider network and
                              * the TPS1H100's internal diag-enable settle
                              * before power/CS become meaningful. */
  CHANNEL_STATE_PULSE_ACTIVE,
  CHANNEL_STATE_FLYBACK,
  CHANNEL_STATE_ABORTING,
  CHANNEL_STATE_FAULT
} ChannelState;

/* Result of a start request. */
typedef enum
{
  CHANNEL_OK = 0,
  CHANNEL_BUSY,
  CHANNEL_BAD_CHANNEL,
  CHANNEL_FAULT_ACTIVE
} ChannelResult;

/* Safe-state / emergency helpers. */
void Outputs_InitSafe(void);
void Outputs_ForceSafeState(void);
void Outputs_EmergencyOff(void);
bool Outputs_IsSafe(void);

/* Low-level decoder control (owned by this module). */
void Channel_DisableAll(void);
bool Channel_Select(uint8_t physical_channel);

/* Non-blocking pulse control. */
ChannelResult Channel_Start(uint8_t physical_channel, uint32_t duration_ms);
void Channel_Abort(void);
void Channel_Task(void);
ChannelState Channel_GetState(void);
bool Channel_HasFault(void);
void Channel_ClearFault(void);

/* Called from the TIM16 hard-timeout ISR. Must stay ISR-safe. */
void Channel_HardTimeoutISR(void);

/*
 * Current-sense telemetry for the last completed pulse (plan Этап 15 / PR11).
 * Sampling/DIAG_EN sequencing is owned internally by this module via
 * current_sense.c; callers (e.g. modbus_device.c) only read the result.
 */
void Channel_GetLastPulseCurrentStats(CurrentSensePulseStats *out);
uint16_t Channel_GetInstantCurrentMa(void);

#endif /* CHANNEL_OUTPUT_H */
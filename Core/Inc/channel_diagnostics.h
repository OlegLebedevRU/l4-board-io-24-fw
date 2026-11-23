#ifndef CHANNEL_DIAGNOSTICS_H
#define CHANNEL_DIAGNOSTICS_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Channel power-line diagnostics (plan Этап 16 / PR12): a short diagnostic
 * pulse, per-channel current baseline and OK/OPEN/SHORT/OVERCURRENT/DEGRADED
 * classification, built entirely on top of:
 *   - channel_output.c  (state machine, safety invariants, hard timeout)
 *   - current_sense.c   (DIAG_EN sequencing, ADC sampling, PR11)
 *
 * This module never drives GPIO directly and never bypasses the channel
 * state machine or the independent hard-timeout timer: a diagnostic pulse
 * is simply a very short Channel_Start(), and a sweep/calibration run is a
 * sequence of such pulses separated by DIAG_SWEEP_GAP_MS. A real safety
 * fault (Channel_HasFault()) always aborts any in-progress sweep/calibration
 * and is never cleared automatically by this module.
 */

typedef enum
{
  DIAG_STATUS_OK = 0,
  DIAG_STATUS_OPEN,
  DIAG_STATUS_SHORT,          /* reserved alias: saturated fault-level, see
                                * DIAG_STATUS_OVERCURRENT classification note */
  DIAG_STATUS_OVERCURRENT,
  DIAG_STATUS_DEGRADED,
  DIAG_STATUS_NOT_CALIBRATED,
  DIAG_STATUS_TIMEOUT,
  DIAG_STATUS_INTERNAL_ERROR,
  /* Reported only on board variants where CurrentSense_IsHardwareSupported()
   * is false; avoids fabricating OK/OPEN/DEGRADED/OVERCURRENT when analog SNS
   * telemetry is not usable. */
  DIAG_STATUS_SENSOR_UNAVAILABLE
} DiagStatus;

/* DIAG_RESULT_FLAGS bits (protocol 0x0326). */
#define DIAG_FLAG_FAULT            (1U << 0) /* TPS1H100/channel fault latched during test */
#define DIAG_FLAG_HARD_TIMEOUT     (1U << 1) /* independent hard-timeout cutoff fired */
#define DIAG_FLAG_SATURATED        (1U << 2) /* ADC pinned at fault-level (CS/SNS) */
#define DIAG_FLAG_SWEEP_ACTIVE     (1U << 3)
#define DIAG_FLAG_CALIBRATING      (1U << 4)
#define DIAG_FLAG_BASELINE_UPDATED (1U << 5) /* set once when a calibration completes */
#define DIAG_FLAG_BUSY             (1U << 6)

void Diagnostics_Init(void);

/* Non-blocking main-loop task; drives the diagnostic pulse/sweep/calibrate
 * sequencing on top of Channel_Task(). Call once per main-loop pass, after
 * Channel_Task(). */
void Diagnostics_Task(void);

/* Cancel queued test/sweep/calibration steps. An already active pulse must be
 * stopped separately through Channel_Abort() so its normal flyback sequence
 * is preserved. */
void Diagnostics_Cancel(void);

/*
 * Start a single-channel diagnostic test. test_ms is clamped to
 * [1, DIAG_T_TEST_MAX_MS] (0 maps to DIAG_T_TEST_DEFAULT_MS). Returns false
 * if diagnostics are already busy, the channel is out of range, or the
 * channel service itself is busy/faulted (channel_output.c state != SAFE).
 */
bool Diagnostics_StartTest(uint8_t physical_channel, uint16_t test_ms);

/* Start a sequential diagnostic sweep of channels 1..24. */
bool Diagnostics_StartSweep(uint16_t test_ms);

/* Run DIAG_CALIBRATION_PULSES short pulses on one channel and store the
 * averaged current profile as that channel's baseline for future
 * OK/DEGRADED classification. */
bool Diagnostics_StartCalibrate(uint8_t physical_channel, uint16_t test_ms);

/* true while a test/sweep/calibration is in progress. */
bool Diagnostics_IsBusy(void);

DiagStatus Diagnostics_GetLastStatus(void);
uint16_t   Diagnostics_GetLastMeasuredMa(void);
uint16_t   Diagnostics_GetLastBaselineMa(void);
uint16_t   Diagnostics_GetLastFlags(void);

/* Compile-time diagnostic pulse ceiling (DIAG_T_TEST_MAX_MS), exposed
 * read-only for the protocol (0x0327). */
uint16_t Diagnostics_GetMaxTestMs(void);

/*
 * Per-channel "solenoid/lock present" map derived from the latest diagnostic
 * pulse on each channel (single test, sweep or calibration). Bit (channel-1):
 *   PresentMask : last test drew i_mean_ma >= DIAG_OPEN_THRESHOLD_MA, i.e. a
 *                 real load (solenoid coil) is wired to that channel.
 *   FaultMask   : last test hit fault-level CS/SNS (short/overcurrent) on
 *                 that channel.
 * A channel never tested since boot/Diagnostics_Init() reads 0 in both masks.
 * Bit 0 = physical channel 1 ... bit 23 = physical channel 24.
 *
 * On the current 1HC100Q/SNS HIL hardware variant CurrentSense_IsHardwareSupported()
 * is true, so these masks are meaningful: saturated/fault-level SNS should
 * classify as DIAG_STATUS_OVERCURRENT and appear in FaultMask.
 */
uint32_t Diagnostics_GetTestedMask(void);
uint32_t Diagnostics_GetLockPresentMask(void);
uint32_t Diagnostics_GetLockFaultMask(void);

/* Per-channel last diagnostic status / measured mean current, physical
 * channel 1..24. An out-of-range channel returns DIAG_STATUS_INTERNAL_ERROR
 * / 0. A channel never tested reads DIAG_STATUS_NOT_CALIBRATED / 0. */
DiagStatus Diagnostics_GetChannelStatus(uint8_t physical_channel);
uint16_t   Diagnostics_GetChannelMeasuredMa(uint8_t physical_channel);

#endif /* CHANNEL_DIAGNOSTICS_H */

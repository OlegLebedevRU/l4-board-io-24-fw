#include "channel_diagnostics.h"

#include "app_config.h"
#include "channel_map.h"
#include "channel_output.h"
#include "current_sense.h"

#include "stm32g0xx_hal.h"

/* Per-channel baseline, RAM-only (persistent storage arrives with PR13). */
typedef struct
{
  uint16_t i_mean_ma;
  uint16_t i_peak_ma;
  uint16_t i_stddev_ma;
  uint16_t sample_count;
  bool     valid;
} ChannelBaseline;

static ChannelBaseline baseline[CHANNEL_PHYSICAL_MAX]; /* index = channel - 1 */

/* Latest per-channel diagnostic result (RAM-only), index = channel - 1.
 * Populated on every completed/faulted pulse (single test, sweep step or
 * calibration step) so a sweep leaves behind a full 24-channel snapshot
 * instead of only the last channel's scalar last_status/last_measured_ma. */
static DiagStatus per_channel_status[CHANNEL_PHYSICAL_MAX];
static uint16_t   per_channel_ma[CHANNEL_PHYSICAL_MAX];
static bool       per_channel_tested[CHANNEL_PHYSICAL_MAX];

typedef enum
{
  DIAG_STATE_IDLE = 0,
  DIAG_STATE_WAIT_PULSE,
  DIAG_STATE_WAIT_GAP
} DiagInternalState;

static DiagInternalState diag_state = DIAG_STATE_IDLE;
static bool     sweep_active = false;
static bool     calibrate_active = false;
static uint8_t  current_channel = 0U;
static uint16_t active_test_ms = 0U;
static uint32_t gap_deadline_ms = 0U;

static uint8_t  calibrate_remaining = 0U;
static uint32_t cal_sum_mean_ma = 0U;
static uint32_t cal_sum_peak_ma = 0U;
static uint32_t cal_sum_stddev_ma = 0U;
static uint16_t cal_count = 0U;

static DiagStatus last_status = DIAG_STATUS_NOT_CALIBRATED;
static uint16_t   last_measured_ma = 0U;
static uint16_t   last_baseline_ma = 0U;
static uint16_t   last_flags = 0U;

/* ------------------------------------------------------------------------- */
/* Helpers                                                                    */
/* ------------------------------------------------------------------------- */

static uint16_t ClampTestMs(uint16_t requested_ms)
{
  if (requested_ms == 0U)
  {
    return DIAG_T_TEST_DEFAULT_MS;
  }
  if (requested_ms > DIAG_T_TEST_MAX_MS)
  {
    return DIAG_T_TEST_MAX_MS;
  }
  return requested_ms;
}

static DiagStatus ClassifyStats(uint8_t channel, const CurrentSensePulseStats *stats)
{
  if (!CurrentSense_IsHardwareSupported())
  {
    /* Board variant without usable analog SNS/current-sense telemetry:
     * reporting OK/OPEN/DEGRADED from stats would be fabricated, so return
     * the honest "cannot measure" status instead. */
    return DIAG_STATUS_SENSOR_UNAVAILABLE;
  }
  if (stats->saturated)
  {
    /* Fault-level CS/SNS: cannot distinguish SHORT from a generic
     * overcurrent/current-limit event without additional rise-time
     * analysis (04-master-switch.md), so both are reported as
     * DIAG_STATUS_OVERCURRENT. */
    return DIAG_STATUS_OVERCURRENT;
  }
  if (stats->sample_count == 0U)
  {
    return DIAG_STATUS_INTERNAL_ERROR;
  }
  if (stats->i_mean_ma < DIAG_OPEN_THRESHOLD_MA)
  {
    return DIAG_STATUS_OPEN;
  }

  const ChannelBaseline *b = &baseline[channel - 1U];
  if (!b->valid)
  {
    return DIAG_STATUS_NOT_CALIBRATED;
  }

  uint32_t lower = ((uint32_t)b->i_mean_ma * (100U - DIAG_BASELINE_TOLERANCE_PCT)) / 100U;
  uint32_t upper = ((uint32_t)b->i_mean_ma * (100U + DIAG_BASELINE_TOLERANCE_PCT)) / 100U;

  if ((stats->i_mean_ma >= lower) && (stats->i_mean_ma <= upper))
  {
    return DIAG_STATUS_OK;
  }
  /* Below or above the tolerance band without saturation: rising contact
   * resistance, degraded coil or noisy profile (04-master-switch.md,
   * "Классификация по CS/SNS"). Treated the same on either side: this
   * module warns rather than blocking the channel outright. */
  return DIAG_STATUS_DEGRADED;
}

static void FinalizeCalibration(void)
{
  if (cal_count == 0U)
  {
    return;
  }
  ChannelBaseline *b = &baseline[current_channel - 1U];
  b->i_mean_ma = (uint16_t)(cal_sum_mean_ma / cal_count);
  b->i_peak_ma = (uint16_t)(cal_sum_peak_ma / cal_count);
  b->i_stddev_ma = (uint16_t)(cal_sum_stddev_ma / cal_count);
  b->sample_count = cal_count;
  b->valid = true;
}

/* Records the outcome of one completed/faulted diagnostic pulse into the
 * per-channel map (Diagnostics_GetLockPresentMask/GetLockFaultMask). Called
 * from both HandlePulseComplete() and HandlePulseFault() so a channel that
 * trips a fault mid-sweep is not left stuck at its previous/untested state. */
static void RecordChannelResult(uint8_t channel, DiagStatus status, uint16_t measured_ma)
{
  if ((channel >= CHANNEL_PHYSICAL_MIN) && (channel <= CHANNEL_PHYSICAL_MAX))
  {
    per_channel_status[channel - 1U] = status;
    per_channel_ma[channel - 1U]     = measured_ma;
    per_channel_tested[channel - 1U] = true;
  }
}

/* Issue exactly one diagnostic pulse on `channel`. On rejection (channel
 * service busy/faulted/out of range) this unconditionally aborts any
 * in-progress sweep/calibration and returns to idle. Does not touch
 * sweep_active/calibrate_active on success: callers own those flags. */
static bool BeginPulse(uint8_t channel)
{
  ChannelResult result = Channel_Start(channel, active_test_ms);

  if (result != CHANNEL_OK)
  {
    last_status = DIAG_STATUS_INTERNAL_ERROR;
    last_measured_ma = 0U;
    last_baseline_ma = baseline[channel - 1U].valid ? baseline[channel - 1U].i_mean_ma : 0U;
    last_flags = 0U;
    sweep_active = false;
    calibrate_active = false;
    diag_state = DIAG_STATE_IDLE;
    return false;
  }

  current_channel = channel;
  diag_state = DIAG_STATE_WAIT_PULSE;
  return true;
}

static void FinishOrAdvanceSweep(void)
{
  if (sweep_active)
  {
    if (current_channel >= CHANNEL_PHYSICAL_MAX)
    {
      sweep_active = false;
      diag_state = DIAG_STATE_IDLE;
      return;
    }
    diag_state = DIAG_STATE_WAIT_GAP;
    gap_deadline_ms = HAL_GetTick() + DIAG_SWEEP_GAP_MS;
    return;
  }
  diag_state = DIAG_STATE_IDLE;
}

static void HandlePulseComplete(void)
{
  CurrentSensePulseStats stats;
  Channel_GetLastPulseCurrentStats(&stats);

  last_status = ClassifyStats(current_channel, &stats);
  last_measured_ma = stats.i_mean_ma;
  last_baseline_ma = baseline[current_channel - 1U].valid
                          ? baseline[current_channel - 1U].i_mean_ma
                          : 0U;
  last_flags = stats.saturated ? DIAG_FLAG_SATURATED : 0U;
  RecordChannelResult(current_channel, last_status, last_measured_ma);

  if (calibrate_active)
  {
    cal_sum_mean_ma += stats.i_mean_ma;
    cal_sum_peak_ma += stats.i_peak_ma;
    cal_sum_stddev_ma += stats.i_stddev_ma;
    cal_count++;

    if (calibrate_remaining > 0U)
    {
      calibrate_remaining--;
    }

    if (calibrate_remaining == 0U)
    {
      FinalizeCalibration();
      calibrate_active = false;
      last_flags |= DIAG_FLAG_BASELINE_UPDATED;
      last_baseline_ma = baseline[current_channel - 1U].i_mean_ma;
      FinishOrAdvanceSweep();
    }
    else
    {
      diag_state = DIAG_STATE_WAIT_GAP;
      gap_deadline_ms = HAL_GetTick() + DIAG_SWEEP_GAP_MS;
    }
    return;
  }

  FinishOrAdvanceSweep();
}

static void HandlePulseFault(void)
{
  CurrentSensePulseStats stats;
  Channel_GetLastPulseCurrentStats(&stats);

  /* stats.saturated is only meaningful with a supported current-sense
   * front-end (see ClassifyStats() / CurrentSense_IsHardwareSupported()).
   * If current-sense is unavailable, do not claim OVERCURRENT from raw ADC
   * state; the fault here is the real safety fault (hard timeout), not a
   * CS/SNS-derived classification. */
  bool cs_supported = CurrentSense_IsHardwareSupported();
  last_status = (cs_supported && stats.saturated) ? DIAG_STATUS_OVERCURRENT
                                                   : DIAG_STATUS_TIMEOUT;
  last_measured_ma = stats.i_mean_ma;
  last_baseline_ma = baseline[current_channel - 1U].valid
                          ? baseline[current_channel - 1U].i_mean_ma
                          : 0U;
  last_flags = DIAG_FLAG_FAULT | DIAG_FLAG_HARD_TIMEOUT;
  if (cs_supported && stats.saturated)
  {
    last_flags |= DIAG_FLAG_SATURATED;
  }
  RecordChannelResult(current_channel, last_status, last_measured_ma);

  /* A real safety fault always aborts any sweep/calibration in progress.
   * The fault stays latched (Channel_ClearFault() is never called here):
   * diagnostics must not silently clear a safety condition. */
  sweep_active = false;
  calibrate_active = false;
  diag_state = DIAG_STATE_IDLE;
}

/* ------------------------------------------------------------------------- */
/* Public API                                                                 */
/* ------------------------------------------------------------------------- */

void Diagnostics_Init(void)
{
  for (uint32_t i = 0U; i < CHANNEL_PHYSICAL_MAX; i++)
  {
    baseline[i].i_mean_ma = 0U;
    baseline[i].i_peak_ma = 0U;
    baseline[i].i_stddev_ma = 0U;
    baseline[i].sample_count = 0U;
    baseline[i].valid = false;

    per_channel_status[i] = DIAG_STATUS_NOT_CALIBRATED;
    per_channel_ma[i]     = 0U;
    per_channel_tested[i] = false;
  }

  diag_state = DIAG_STATE_IDLE;
  sweep_active = false;
  calibrate_active = false;
  current_channel = 0U;
  active_test_ms = 0U;
  calibrate_remaining = 0U;
  cal_sum_mean_ma = 0U;
  cal_sum_peak_ma = 0U;
  cal_sum_stddev_ma = 0U;
  cal_count = 0U;

  last_status = DIAG_STATUS_NOT_CALIBRATED;
  last_measured_ma = 0U;
  last_baseline_ma = 0U;
  last_flags = 0U;
}

bool Diagnostics_IsBusy(void)
{
  return diag_state != DIAG_STATE_IDLE;
}

void Diagnostics_Cancel(void)
{
  sweep_active = false;
  calibrate_active = false;
  diag_state = DIAG_STATE_IDLE;
}

bool Diagnostics_StartTest(uint8_t physical_channel, uint16_t test_ms)
{
  if (Diagnostics_IsBusy())
  {
    return false;
  }
  if ((physical_channel < CHANNEL_PHYSICAL_MIN) || (physical_channel > CHANNEL_PHYSICAL_MAX))
  {
    last_status = DIAG_STATUS_INTERNAL_ERROR;
    return false;
  }

  sweep_active = false;
  calibrate_active = false;
  active_test_ms = ClampTestMs(test_ms);

  return BeginPulse(physical_channel);
}

bool Diagnostics_StartSweep(uint16_t test_ms)
{
  if (Diagnostics_IsBusy())
  {
    return false;
  }

  sweep_active = true;
  calibrate_active = false;
  active_test_ms = ClampTestMs(test_ms);

  return BeginPulse(CHANNEL_PHYSICAL_MIN);
}

bool Diagnostics_StartCalibrate(uint8_t physical_channel, uint16_t test_ms)
{
  if (Diagnostics_IsBusy())
  {
    return false;
  }
  if ((physical_channel < CHANNEL_PHYSICAL_MIN) || (physical_channel > CHANNEL_PHYSICAL_MAX))
  {
    last_status = DIAG_STATUS_INTERNAL_ERROR;
    return false;
  }

  sweep_active = false;
  calibrate_active = true;
  calibrate_remaining = DIAG_CALIBRATION_PULSES;
  cal_sum_mean_ma = 0U;
  cal_sum_peak_ma = 0U;
  cal_sum_stddev_ma = 0U;
  cal_count = 0U;
  active_test_ms = ClampTestMs(test_ms);

  return BeginPulse(physical_channel);
}

void Diagnostics_Task(void)
{
  uint32_t now = HAL_GetTick();

  switch (diag_state)
  {
    case DIAG_STATE_IDLE:
      break;

    case DIAG_STATE_WAIT_PULSE:
    {
      ChannelState cs = Channel_GetState();
      if (cs == CHANNEL_STATE_SAFE)
      {
        HandlePulseComplete();
      }
      else if (cs == CHANNEL_STATE_FAULT)
      {
        HandlePulseFault();
      }
      /* Otherwise the pulse is still running; nothing to do this pass. */
      break;
    }

    case DIAG_STATE_WAIT_GAP:
      if ((int32_t)(now - gap_deadline_ms) >= 0)
      {
        if (calibrate_active || sweep_active)
        {
          uint8_t next_channel =
              calibrate_active ? current_channel : (uint8_t)(current_channel + 1U);
          (void)BeginPulse(next_channel);
        }
        else
        {
          diag_state = DIAG_STATE_IDLE;
        }
      }
      break;

    default:
      diag_state = DIAG_STATE_IDLE;
      break;
  }
}

DiagStatus Diagnostics_GetLastStatus(void)
{
  return last_status;
}

uint16_t Diagnostics_GetLastMeasuredMa(void)
{
  return last_measured_ma;
}

uint16_t Diagnostics_GetLastBaselineMa(void)
{
  return last_baseline_ma;
}

uint16_t Diagnostics_GetLastFlags(void)
{
  uint16_t flags = last_flags;

  if (sweep_active)
  {
    flags |= DIAG_FLAG_SWEEP_ACTIVE;
  }
  if (calibrate_active)
  {
    flags |= DIAG_FLAG_CALIBRATING;
  }
  if (Diagnostics_IsBusy())
  {
    flags |= DIAG_FLAG_BUSY;
  }

  return flags;
}

uint16_t Diagnostics_GetMaxTestMs(void)
{
  return DIAG_T_TEST_MAX_MS;
}

uint32_t Diagnostics_GetTestedMask(void)
{
  uint32_t mask = 0U;
  for (unsigned i = 0; i < CHANNEL_PHYSICAL_MAX; i++)
  {
    if (per_channel_tested[i]) { mask |= 1UL << i; }
  }
  return mask;
}

uint32_t Diagnostics_GetLockPresentMask(void)
{
  uint32_t mask = 0U;
  for (uint32_t i = 0U; i < CHANNEL_PHYSICAL_MAX; i++)
  {
    if (per_channel_tested[i] && (per_channel_ma[i] >= DIAG_OPEN_THRESHOLD_MA))
    {
      mask |= (1UL << i);
    }
  }
  return mask;
}

uint32_t Diagnostics_GetLockFaultMask(void)
{
  uint32_t mask = 0U;
  for (uint32_t i = 0U; i < CHANNEL_PHYSICAL_MAX; i++)
  {
    if (per_channel_tested[i] && (per_channel_status[i] == DIAG_STATUS_OVERCURRENT))
    {
      mask |= (1UL << i);
    }
  }
  return mask;
}

DiagStatus Diagnostics_GetChannelStatus(uint8_t physical_channel)
{
  if ((physical_channel < CHANNEL_PHYSICAL_MIN) || (physical_channel > CHANNEL_PHYSICAL_MAX))
  {
    return DIAG_STATUS_INTERNAL_ERROR;
  }
  return per_channel_status[physical_channel - 1U];
}

uint16_t Diagnostics_GetChannelMeasuredMa(uint8_t physical_channel)
{
  if ((physical_channel < CHANNEL_PHYSICAL_MIN) || (physical_channel > CHANNEL_PHYSICAL_MAX))
  {
    return 0U;
  }
  return per_channel_ma[physical_channel - 1U];
}

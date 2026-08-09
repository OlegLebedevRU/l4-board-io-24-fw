#include "current_sense.h"

#include "app_config.h"
#include "board_pins.h"

#include "stm32g0xx_hal.h"

#include <stddef.h>

/* Owned by main.c / MX_ADC1_Init(). Single regular channel, 12-bit,
 * software-triggered, PB2 / ADC1_IN10 (TPS1H100 CS/SNS). */
extern ADC_HandleTypeDef hadc1;

/* Bounded poll timeout for a single conversion (ms). The configured sampling
 * time (160.5 ADC cycles, main.c MX_ADC1_Init) plus 12-bit conversion still
 * completes in well under 50 us at the HSI-derived ADC clock; this timeout
 * only guards against a stalled/unresponsive ADC and must never block the
 * caller for anything resembling a real pulse duration. */
#define ADC_POLL_TIMEOUT_MS (2U)

static bool     diag_enabled = false;
static bool     sampling_active = false;
static bool     short_circuit_seen = false;

/* Running accumulators for the pulse currently in progress. */
static uint32_t acc_sum_ma;
static uint64_t acc_sum_sq_ma;
static uint32_t acc_sum_raw;
static uint64_t acc_sum_sq_raw;
static uint32_t acc_count;
static uint16_t acc_peak_ma;
static uint16_t acc_min_ma;
static uint16_t acc_raw_first;
static uint16_t acc_raw_last;
static uint16_t acc_raw_min;
static uint16_t acc_raw_max;
static bool     acc_saturated;
static uint32_t acc_saturation_count;
static uint32_t acc_settle_remaining;
static uint32_t acc_settle_skipped;
static uint32_t acc_adc_error_count;

static CurrentSensePulseStats last_pulse;

/* ------------------------------------------------------------------------- */
/* Raw ADC <-> mA conversion                                                  */
/* ------------------------------------------------------------------------- */

static uint16_t Raw_ToMilliAmps(uint32_t raw)
{
  /* Two-step integer math (mV, then mA) avoids uint32_t overflow that a
   * single-step raw*VREF*K/(FULL_SCALE*RCS) multiplication would hit. */
  uint32_t mv = (raw * ADC_VREF_MV) / ADC_FULL_SCALE;
  uint32_t ma = (mv * CS_K_FACTOR) / CS_RCS_OHM;
  /* Field calibration multiplier, see app_config.h CS_CAL_NUM/DEN. Default
   * 1:1 so this is a no-op until deliberately re-derived on hardware. */
  ma = (ma * CS_CAL_NUM) / CS_CAL_DEN;
  if (ma > 0xFFFFU)
  {
    ma = 0xFFFFU;
  }
  return (uint16_t)ma;
}

/* Bounded, polled single conversion. Returns false (raw untouched) on
 * failure/timeout so callers can treat the sample as "no data" rather than
 * silently reporting 0 mA. */
static bool Adc_ReadRawBlocking(uint32_t *raw)
{
  if (HAL_ADC_Start(&hadc1) != HAL_OK)
  {
    return false;
  }

  if (HAL_ADC_PollForConversion(&hadc1, ADC_POLL_TIMEOUT_MS) != HAL_OK)
  {
    (void)HAL_ADC_Stop(&hadc1);
    return false;
  }

  *raw = HAL_ADC_GetValue(&hadc1);
  (void)HAL_ADC_Stop(&hadc1);
  return true;
}

/* ------------------------------------------------------------------------- */
/* Public API                                                                 */
/* ------------------------------------------------------------------------- */

void CurrentSense_Init(void)
{
  (void)HAL_ADCEx_Calibration_Start(&hadc1);

  diag_enabled = false;
  sampling_active = false;
  short_circuit_seen = false;
  acc_sum_ma = 0U;
  acc_sum_sq_ma = 0U;
  acc_sum_raw = 0U;
  acc_sum_sq_raw = 0U;
  acc_count = 0U;
  acc_peak_ma = 0U;
  acc_min_ma = 0U;
  acc_raw_first = 0U;
  acc_raw_last = 0U;
  acc_raw_min = 0U;
  acc_raw_max = 0U;
  acc_saturated = false;
  acc_saturation_count = 0U;
  acc_settle_remaining = 0U;
  acc_settle_skipped = 0U;
  acc_adc_error_count = 0U;

  last_pulse.i_peak_ma = 0U;
  last_pulse.i_min_ma = 0U;
  last_pulse.i_mean_ma = 0U;
  last_pulse.i_stddev_ma = 0U;
  last_pulse.raw_first = 0U;
  last_pulse.raw_last = 0U;
  last_pulse.raw_min = 0U;
  last_pulse.raw_max = 0U;
  last_pulse.raw_mean = 0U;
  last_pulse.raw_stddev = 0U;
  last_pulse.sample_count = 0U;
  last_pulse.saturation_count = 0U;
  last_pulse.settle_skip_count = 0U;
  last_pulse.adc_error_count = 0U;
  last_pulse.saturated = false;
  last_pulse.valid = false;
}

void CurrentSense_DiagEnable(void)
{
  HAL_GPIO_WritePin(DIAG_EN_GPIO_Port, DIAG_EN_Pin, GPIO_PIN_SET);
  diag_enabled = true;
}

void CurrentSense_DiagDisable(void)
{
  HAL_GPIO_WritePin(DIAG_EN_GPIO_Port, DIAG_EN_Pin, GPIO_PIN_RESET);
  diag_enabled = false;
}

void CurrentSense_BeginPulse(void)
{
  acc_sum_ma = 0U;
  acc_sum_sq_ma = 0U;
  acc_sum_raw = 0U;
  acc_sum_sq_raw = 0U;
  acc_count = 0U;
  acc_peak_ma = 0U;
  acc_min_ma = 0U;
  acc_raw_first = 0U;
  acc_raw_last = 0U;
  acc_raw_min = 0U;
  acc_raw_max = 0U;
  acc_saturated = false;
  acc_saturation_count = 0U;
  acc_settle_remaining = CS_SETTLE_SAMPLES_TO_SKIP;
  acc_settle_skipped = 0U;
  acc_adc_error_count = 0U;
  sampling_active = true;
}

void CurrentSense_Sample(void)
{
  uint32_t raw;

  if (!sampling_active || !diag_enabled)
  {
    return;
  }

  if (!Adc_ReadRawBlocking(&raw))
  {
    acc_adc_error_count++;
    return;
  }

  bool raw_saturated = (raw >= CS_ADC_SATURATION_RAW);
  if (raw_saturated)
  {
    acc_saturated = true;
    short_circuit_seen = true;
    acc_saturation_count++;
  }

  if ((acc_settle_remaining > 0U) && !raw_saturated)
  {
    /* Discard readings taken before CS/SNS + ADC input have settled onto the
     * new load current (app_config.h CS_SETTLE_SAMPLES_TO_SKIP); do not fold
     * them into peak/mean/stddev. */
    acc_settle_remaining--;
    acc_settle_skipped++;
    return;
  }

  uint16_t ma = Raw_ToMilliAmps(raw);

  if (acc_count == 0U)
  {
    acc_raw_first = (uint16_t)raw;
    acc_raw_min = (uint16_t)raw;
    acc_raw_max = (uint16_t)raw;
  }
  acc_raw_last = (uint16_t)raw;

  if ((acc_count == 0U) || (ma < acc_min_ma))
  {
    acc_min_ma = ma;
  }
  if (ma > acc_peak_ma)
  {
    acc_peak_ma = ma;
  }
  if (raw < acc_raw_min)
  {
    acc_raw_min = (uint16_t)raw;
  }
  if (raw > acc_raw_max)
  {
    acc_raw_max = (uint16_t)raw;
  }

  acc_sum_ma += ma;
  acc_sum_sq_ma += (uint64_t)ma * (uint64_t)ma;
  acc_sum_raw += raw;
  acc_sum_sq_raw += (uint64_t)raw * (uint64_t)raw;
  acc_count++;
}

/* Small integer square root (Newton's method), sufficient for mA-scale
 * variance values; avoids pulling in <math.h> floating point sqrt. */
static uint32_t IntegerSqrt(uint64_t value)
{
  if (value == 0U)
  {
    return 0U;
  }

  uint64_t x = value;
  uint64_t y = (x + 1U) / 2U;
  while (y < x)
  {
    x = y;
    y = (x + (value / x)) / 2U;
  }
  return (uint32_t)x;
}

void CurrentSense_EndPulse(void)
{
  sampling_active = false;

  if (acc_count == 0U)
  {
    last_pulse.i_peak_ma = 0U;
    last_pulse.i_min_ma = 0U;
    last_pulse.i_mean_ma = 0U;
    last_pulse.i_stddev_ma = 0U;
    last_pulse.raw_first = 0U;
    last_pulse.raw_last = 0U;
    last_pulse.raw_min = 0U;
    last_pulse.raw_max = 0U;
    last_pulse.raw_mean = 0U;
    last_pulse.raw_stddev = 0U;
    last_pulse.sample_count = 0U;
    last_pulse.saturation_count = (uint16_t)((acc_saturation_count > 0xFFFFU) ? 0xFFFFU : acc_saturation_count);
    last_pulse.settle_skip_count = (uint16_t)((acc_settle_skipped > 0xFFFFU) ? 0xFFFFU : acc_settle_skipped);
    last_pulse.adc_error_count = (uint16_t)((acc_adc_error_count > 0xFFFFU) ? 0xFFFFU : acc_adc_error_count);
    last_pulse.saturated = acc_saturated;
    last_pulse.valid = true;
    return;
  }

  uint32_t mean = acc_sum_ma / acc_count;
  uint64_t mean_sq = (uint64_t)mean * (uint64_t)mean;
  uint64_t mean_of_sq = acc_sum_sq_ma / acc_count;
  uint64_t variance = (mean_of_sq > mean_sq) ? (mean_of_sq - mean_sq) : 0U;
  uint32_t raw_mean = acc_sum_raw / acc_count;
  uint64_t raw_mean_sq = (uint64_t)raw_mean * (uint64_t)raw_mean;
  uint64_t raw_mean_of_sq = acc_sum_sq_raw / acc_count;
  uint64_t raw_variance = (raw_mean_of_sq > raw_mean_sq) ? (raw_mean_of_sq - raw_mean_sq) : 0U;

  last_pulse.i_peak_ma = acc_peak_ma;
  last_pulse.i_min_ma = acc_min_ma;
  last_pulse.i_mean_ma = (uint16_t)mean;
  last_pulse.i_stddev_ma = (uint16_t)IntegerSqrt(variance);
  last_pulse.raw_first = acc_raw_first;
  last_pulse.raw_last = acc_raw_last;
  last_pulse.raw_min = acc_raw_min;
  last_pulse.raw_max = acc_raw_max;
  last_pulse.raw_mean = (uint16_t)raw_mean;
  last_pulse.raw_stddev = (uint16_t)IntegerSqrt(raw_variance);
  last_pulse.sample_count = (uint16_t)((acc_count > 0xFFFFU) ? 0xFFFFU : acc_count);
  last_pulse.saturation_count = (uint16_t)((acc_saturation_count > 0xFFFFU) ? 0xFFFFU : acc_saturation_count);
  last_pulse.settle_skip_count = (uint16_t)((acc_settle_skipped > 0xFFFFU) ? 0xFFFFU : acc_settle_skipped);
  last_pulse.adc_error_count = (uint16_t)((acc_adc_error_count > 0xFFFFU) ? 0xFFFFU : acc_adc_error_count);
  last_pulse.saturated = acc_saturated;
  last_pulse.valid = true;
}

uint16_t CurrentSense_GetInstantMa(void)
{
  uint32_t raw;

  if (!diag_enabled)
  {
    return 0U;
  }
  if (!Adc_ReadRawBlocking(&raw))
  {
    return 0U;
  }
  return Raw_ToMilliAmps(raw);
}

void CurrentSense_GetLastPulseStats(CurrentSensePulseStats *out)
{
  if (out == NULL)
  {
    return;
  }
  *out = last_pulse;
}

bool CurrentSense_LastPulseWasFaultLevel(void)
{
  return last_pulse.valid && last_pulse.saturated;
}

bool CurrentSense_ActivePulseIsFaultLevel(void)
{
  return sampling_active && acc_saturated;
}

bool CurrentSense_HasShortCircuit(void)
{
  return short_circuit_seen;
}

bool CurrentSense_IsHardwareSupported(void)
{
  /* Current HIL hardware (2026-08-08): U2 top marking `1HC100Q`, SNS -> PB2
   * with 1.2 kOhm to GND. Bench data confirms useful analog telemetry:
   * normal channel 2 is below full-scale, shorted channel 3 saturates ADC.
   * Keep this as a function so a future board-variant/config switch can be
   * added without changing callers. */
  return true;
}


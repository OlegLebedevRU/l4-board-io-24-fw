#include "current_sense.h"

#include "app_config.h"
#include "board_pins.h"

#include "stm32g0xx_hal.h"

#include <stddef.h>

/* Owned by main.c / MX_ADC1_Init(). Single regular channel, 12-bit,
 * software-triggered, PB2 / ADC1_IN10 (TPS1H100 CS/SNS). */
extern ADC_HandleTypeDef hadc1;

/* Bounded poll timeout for a single conversion (ms). The configured sampling
 * time (1.5 ADC cycles) completes in well under 1 us; this timeout only
 * guards against a stalled/unresponsive ADC and must never block the caller
 * for the length of a real conversion. */
#define ADC_POLL_TIMEOUT_MS (2U)

static bool     diag_enabled = false;
static bool     sampling_active = false;

/* Running accumulators for the pulse currently in progress. */
static uint32_t acc_sum_ma;
static uint64_t acc_sum_sq_ma;
static uint32_t acc_count;
static uint16_t acc_peak_ma;
static uint16_t acc_min_ma;
static bool     acc_saturated;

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
  acc_sum_ma = 0U;
  acc_sum_sq_ma = 0U;
  acc_count = 0U;
  acc_peak_ma = 0U;
  acc_min_ma = 0U;
  acc_saturated = false;

  last_pulse.i_peak_ma = 0U;
  last_pulse.i_min_ma = 0U;
  last_pulse.i_mean_ma = 0U;
  last_pulse.i_stddev_ma = 0U;
  last_pulse.sample_count = 0U;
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
  acc_count = 0U;
  acc_peak_ma = 0U;
  acc_min_ma = 0U;
  acc_saturated = false;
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
    return;
  }

  if (raw >= CS_ADC_SATURATION_RAW)
  {
    acc_saturated = true;
  }

  uint16_t ma = Raw_ToMilliAmps(raw);

  if ((acc_count == 0U) || (ma < acc_min_ma))
  {
    acc_min_ma = ma;
  }
  if (ma > acc_peak_ma)
  {
    acc_peak_ma = ma;
  }

  acc_sum_ma += ma;
  acc_sum_sq_ma += (uint64_t)ma * (uint64_t)ma;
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
    last_pulse.sample_count = 0U;
    last_pulse.saturated = acc_saturated;
    last_pulse.valid = true;
    return;
  }

  uint32_t mean = acc_sum_ma / acc_count;
  uint64_t mean_sq = (uint64_t)mean * (uint64_t)mean;
  uint64_t mean_of_sq = acc_sum_sq_ma / acc_count;
  uint64_t variance = (mean_of_sq > mean_sq) ? (mean_of_sq - mean_sq) : 0U;

  last_pulse.i_peak_ma = acc_peak_ma;
  last_pulse.i_min_ma = acc_min_ma;
  last_pulse.i_mean_ma = (uint16_t)mean;
  last_pulse.i_stddev_ma = (uint16_t)IntegerSqrt(variance);
  last_pulse.sample_count = (uint16_t)((acc_count > 0xFFFFU) ? 0xFFFFU : acc_count);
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

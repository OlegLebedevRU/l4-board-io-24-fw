#ifndef CURRENT_SENSE_H
#define CURRENT_SENSE_H

#include <stdbool.h>
#include <stdint.h>

/*
 * ADC-based current-sense driver for the high-side switch SNS node
 * (PB2 / ADC1_IN10). Plan Этап 15 / PR11: ADC calibration, DIAG_EN
 * sequencing, polled sampling during a channel pulse and raw->mA
 * conversion. See:
 *   docs/hardware-reference/l4-board-io-24/docs/04-master-switch.md
 *   docs/FW_DEVELOPMENT_PLAN.md, Этап 15 / PR11
 *
 * CURRENT HIL HARDWARE FACT (2026-08-08): U2 top marking is `1HC100Q`; SNS
 * is connected to PB2 with 1.2 kOhm to GND. Raw ADC telemetry is usable for
 * distinguishing normal current from fault-level saturation. The mA values
 * are provisional until the exact SNS ratio is re-confirmed; raw ADC fields
 * in CurrentSensePulseStats are the preferred PCB-tuning evidence.
 *
 * Ownership: this module only reads PB2/ADC1 and drives DIAG_EN. It never
 * touches EN_LO/EN_HI/MASTER_SW_EN; those stay owned by channel_output.c.
 * DIAG_EN is only ever asserted while a channel is actively selected for a
 * measured pulse (AGENTS.md §18: DIAG_EN active only during measurement).
 */

typedef struct
{
  uint16_t i_peak_ma;    /* Highest sample of the pulse. */
  uint16_t i_min_ma;     /* Lowest sample of the pulse (0 if no samples). */
  uint16_t i_mean_ma;    /* Arithmetic mean over the pulse. */
  uint16_t i_stddev_ma;  /* Population standard deviation over the pulse. */
  uint16_t raw_first;    /* First accepted raw ADC sample after settle skip. */
  uint16_t raw_last;     /* Last accepted raw ADC sample. */
  uint16_t raw_min;      /* Lowest accepted raw ADC sample. */
  uint16_t raw_max;      /* Highest accepted raw ADC sample. */
  uint16_t raw_mean;     /* Arithmetic mean of accepted raw ADC samples. */
  uint16_t raw_stddev;   /* Population standard deviation of raw ADC samples. */
  uint16_t sample_count; /* Number of samples folded into this record. */
  uint16_t saturation_count;   /* Accepted samples at/above CS_ADC_SATURATION_RAW. */
  uint16_t settle_skip_count;  /* Samples intentionally skipped before settle. */
  uint16_t adc_error_count;    /* ADC read failures during the pulse. */
  bool     saturated;    /* At least one sample pinned near ADC full-scale:
                           * treated as TPS1H100 fault-level per HW contract. */
  bool     valid;        /* false until a pulse has completed at least once. */
} CurrentSensePulseStats;

/* Runs ADC calibration once (HAL_ADCEx_Calibration_Start). Call after
 * MX_ADC1_Init() and before any channel pulse. Never touches DIAG_EN. */
void CurrentSense_Init(void);

/* Enable/disable the TPS1H100 analog diagnostics path (PA15 / DIAG_EN).
 * Owned exclusively by this module; do not toggle DIAG_EN elsewhere. */
void CurrentSense_DiagEnable(void);
void CurrentSense_DiagDisable(void);

/* Reset the running accumulators for a new pulse. Call once, right after
 * DIAG_EN is asserted and before MASTER_SW_EN is asserted. */
void CurrentSense_BeginPulse(void);

/* Take one polled single-conversion ADC sample and fold it into the running
 * pulse accumulators. Bounded by a short HAL_ADC_PollForConversion timeout;
 * intended to be called once per Channel_Task() pass during PULSE_ACTIVE
 * (~1 kHz), which is far below the datasheet-suggested 10..50 kS/s burst rate
 * but sufficient for mean/peak/fault-level trend over a 200..700 ms pulse.
 * A full-rate ADC+timer/DMA capture is a documented follow-up (not in PR11). */
void CurrentSense_Sample(void);

/* Finalise mean/stddev/min/max for the just-completed pulse into the
 * "last pulse" snapshot, then stop accumulating. Safe to call from a fault
 * path even if BeginPulse() was never called (produces an empty record). */
void CurrentSense_EndPulse(void);

/* Instantaneous current, sampled on demand (blocking single conversion,
 * bounded timeout). Returns 0 if DIAG_EN is not enabled or the read fails. */
uint16_t CurrentSense_GetInstantMa(void);

/* Snapshot of the most recently completed pulse's statistics. */
void CurrentSense_GetLastPulseStats(CurrentSensePulseStats *out);

/* true if the last completed pulse saturated the ADC (fault-level per the
 * TPS1H100 CS/SNS contract: 04-master-switch.md). */
bool CurrentSense_LastPulseWasFaultLevel(void);

/* true while the currently accumulating pulse has already observed at least
 * one fault-level/saturated ADC sample. Intended for immediate pulse cutoff
 * in channel_output.c; final classification still uses EndPulse() stats. */
bool CurrentSense_ActivePulseIsFaultLevel(void);

/* True after any pulse since boot reached the CS/SNS fault-level threshold.
 * Cleared only by CurrentSense_Init() after reset. */
bool CurrentSense_HasShortCircuit(void);

/*
 * true for the current `1HC100Q`/SNS HIL hardware variant. Kept as a function
 * so future board revisions can make this config- or hardware-detection
 * driven without changing diagnostics call sites.
 */
bool CurrentSense_IsHardwareSupported(void);

#endif /* CURRENT_SENSE_H */

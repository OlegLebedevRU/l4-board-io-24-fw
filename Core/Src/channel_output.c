#include "channel_output.h"
#include "app_config.h"
#include "board_pins.h"
#include "channel_map.h"

/* TIM16 provides the independent hardware hard-timeout cutoff. */
extern TIM_HandleTypeDef htim16;

static volatile ChannelState channel_state = CHANNEL_STATE_SAFE;
static volatile bool         fault_latched = false;
static volatile bool         abort_requested = false;
static volatile bool         hard_timeout_hit = false;

static uint8_t  active_channel = 0U;
static uint32_t pulse_duration_ms = 0U;
static uint32_t state_deadline_ms = 0U;

/* ------------------------------------------------------------------------- */
/* Low-level GPIO helpers                                                     */
/* ------------------------------------------------------------------------- */

static void Decoder_SetAddress(uint8_t address)
{
  HAL_GPIO_WritePin(DECODER_A0_GPIO_Port, DECODER_A0_Pin,
      ((address & 0x01U) != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
  HAL_GPIO_WritePin(DECODER_A1_GPIO_Port, DECODER_A1_Pin,
      ((address & 0x02U) != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
  HAL_GPIO_WritePin(DECODER_A2_GPIO_Port, DECODER_A2_Pin,
      ((address & 0x04U) != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
  HAL_GPIO_WritePin(DECODER_A3_GPIO_Port, DECODER_A3_Pin,
      ((address & 0x08U) != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void Channel_DisableAll(void)
{
  /* Setting either pin high first can only reduce the active decoder count. */
  HAL_GPIO_WritePin(EN_LO_GPIO_Port, EN_LO_Pin, GPIO_PIN_SET);
  HAL_GPIO_WritePin(EN_HI_GPIO_Port, EN_HI_Pin, GPIO_PIN_SET);
}

void Outputs_ForceSafeState(void)
{
  Channel_DisableAll();
  HAL_GPIO_WritePin(MASTER_SW_EN_GPIO_Port, MASTER_SW_EN_Pin, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(DIAG_EN_GPIO_Port, DIAG_EN_Pin, GPIO_PIN_RESET);
}

/*
 * Emergency shutdown independent of HAL state. Uses direct BSRR writes and
 * avoids delays, allocation and peripheral dependencies so it stays valid
 * from fault handlers and the hard-timeout ISR.
 *
 * Safe-state target: EN_LO=1, EN_HI=1, MASTER_SW_EN=0, DIAG_EN=0.
 */
void Outputs_EmergencyOff(void)
{
  /* GPIOA: set EN_LO (PA12), reset DIAG_EN (PA15). */
  EN_LO_GPIO_Port->BSRR = (uint32_t)EN_LO_Pin;
  DIAG_EN_GPIO_Port->BSRR = ((uint32_t)DIAG_EN_Pin) << 16U;
  /* GPIOB: set EN_HI (PB4), reset MASTER_SW_EN (PB5). */
  EN_HI_GPIO_Port->BSRR = (uint32_t)EN_HI_Pin;
  MASTER_SW_EN_GPIO_Port->BSRR = ((uint32_t)MASTER_SW_EN_Pin) << 16U;
}

bool Outputs_IsSafe(void)
{
  bool en_lo_off  = (HAL_GPIO_ReadPin(EN_LO_GPIO_Port, EN_LO_Pin) == GPIO_PIN_SET);
  bool en_hi_off  = (HAL_GPIO_ReadPin(EN_HI_GPIO_Port, EN_HI_Pin) == GPIO_PIN_SET);
  bool master_off = (HAL_GPIO_ReadPin(MASTER_SW_EN_GPIO_Port, MASTER_SW_EN_Pin) == GPIO_PIN_RESET);
  bool diag_off   = (HAL_GPIO_ReadPin(DIAG_EN_GPIO_Port, DIAG_EN_Pin) == GPIO_PIN_RESET);

  return en_lo_off && en_hi_off && master_off && diag_off;
}

void Outputs_InitSafe(void)
{
  Outputs_ForceSafeState();
  Decoder_SetAddress(0U);
  channel_state = CHANNEL_STATE_SAFE;
  fault_latched = false;
  abort_requested = false;
  hard_timeout_hit = false;
  active_channel = 0U;
}

bool Channel_Select(uint8_t physical_channel)
{
  ChannelDecoder decoder;
  uint8_t decoder_address;

  Channel_DisableAll();
  HAL_GPIO_WritePin(MASTER_SW_EN_GPIO_Port, MASTER_SW_EN_Pin, GPIO_PIN_RESET);
  CurrentSense_DiagDisable();

  if (!Channel_Map(physical_channel, &decoder, &decoder_address))
  {
    Outputs_ForceSafeState();
    return false;
  }

  Decoder_SetAddress(decoder_address);

  if (decoder == CHANNEL_DECODER_LOW)
  {
    HAL_GPIO_WritePin(EN_LO_GPIO_Port, EN_LO_Pin, GPIO_PIN_RESET);
  }
  else
  {
    HAL_GPIO_WritePin(EN_HI_GPIO_Port, EN_HI_Pin, GPIO_PIN_RESET);
  }

  /*
   * Enable the TPS1H100 analog diagnostics path and arm the current-sense
   * accumulators now that the channel is selected but before MASTER_SW_EN is
   * asserted (04-master-switch.md, "Рабочий импульс открытия" steps 3..6).
   */
  CurrentSense_DiagEnable();
  CurrentSense_BeginPulse();

  return true;
}

/* ------------------------------------------------------------------------- */
/* Hard-timeout timer control                                                 */
/* ------------------------------------------------------------------------- */

static void HardTimeout_Start(void)
{
  __HAL_TIM_SET_COUNTER(&htim16, 0U);
  __HAL_TIM_CLEAR_FLAG(&htim16, TIM_FLAG_UPDATE);
  (void)HAL_TIM_Base_Start_IT(&htim16);
}

static void HardTimeout_Stop(void)
{
  (void)HAL_TIM_Base_Stop_IT(&htim16);
}

void Channel_HardTimeoutISR(void)
{
  Outputs_EmergencyOff();
  hard_timeout_hit = true;
  fault_latched = true;
  channel_state = CHANNEL_STATE_FAULT;
}

/* ------------------------------------------------------------------------- */
/* Safety invariants                                                          */
/* ------------------------------------------------------------------------- */

static void EnterFault(void)
{
  Outputs_EmergencyOff();
  HardTimeout_Stop();
  CurrentSense_DiagDisable();
  CurrentSense_EndPulse();
  fault_latched = true;
  active_channel = 0U;
  channel_state = CHANNEL_STATE_FAULT;
}

static bool Invariants_Hold(void)
{
  bool en_lo_active = (HAL_GPIO_ReadPin(EN_LO_GPIO_Port, EN_LO_Pin) == GPIO_PIN_RESET);
  bool en_hi_active = (HAL_GPIO_ReadPin(EN_HI_GPIO_Port, EN_HI_Pin) == GPIO_PIN_RESET);
  bool master_on    = (HAL_GPIO_ReadPin(MASTER_SW_EN_GPIO_Port, MASTER_SW_EN_Pin) == GPIO_PIN_SET);

  /* Both decoders enabled is never allowed. */
  if (en_lo_active && en_hi_active)
  {
    return false;
  }

  /* In SAFE the power path must be fully de-energised. */
  if (channel_state == CHANNEL_STATE_SAFE)
  {
    if (master_on || en_lo_active || en_hi_active)
    {
      return false;
    }
  }

  /* Master switch on without a selected channel is forbidden. */
  if (master_on && (active_channel == 0U))
  {
    return false;
  }

  return true;
}

/* ------------------------------------------------------------------------- */
/* Public non-blocking pulse control                                          */
/* ------------------------------------------------------------------------- */

ChannelResult Channel_Start(uint8_t physical_channel, uint32_t duration_ms)
{
  if (fault_latched || (channel_state == CHANNEL_STATE_FAULT))
  {
    return CHANNEL_FAULT_ACTIVE;
  }

  if (channel_state != CHANNEL_STATE_SAFE)
  {
    return CHANNEL_BUSY;
  }

  if ((physical_channel < CHANNEL_PHYSICAL_MIN) ||
      (physical_channel > CHANNEL_PHYSICAL_MAX))
  {
    Outputs_ForceSafeState();
    return CHANNEL_BAD_CHANNEL;
  }

  /* Clamp the requested duration to the compile-time hard limit before use. */
  if (duration_ms > HARD_SAFETY_LIMIT_MS)
  {
    duration_ms = HARD_SAFETY_LIMIT_MS;
  }

  active_channel = physical_channel;
  pulse_duration_ms = duration_ms;
  abort_requested = false;

  /* Begin the break-before-make gap with every output already de-energised. */
  Outputs_ForceSafeState();
  state_deadline_ms = HAL_GetTick() + BREAK_BEFORE_MAKE_MS;
  channel_state = CHANNEL_STATE_BREAK_BEFORE_MAKE;

  return CHANNEL_OK;
}

void Channel_Abort(void)
{
  abort_requested = true;
}

ChannelState Channel_GetState(void)
{
  return channel_state;
}

bool Channel_HasFault(void)
{
  return fault_latched;
}

void Channel_ClearFault(void)
{
  if (channel_state == CHANNEL_STATE_FAULT)
  {
    Outputs_ForceSafeState();
    HardTimeout_Stop();
    CurrentSense_DiagDisable();
    fault_latched = false;
    hard_timeout_hit = false;
    abort_requested = false;
    active_channel = 0U;
    channel_state = CHANNEL_STATE_SAFE;
  }
}

static void BeginFlyback(void)
{
  /* Channel MOSFET off first; master switch stays on for the flyback pause.
   * CS/SNS no longer reflects load current once the channel MOSFET is off
   * (flyback current bypasses TPS1H100 via SS34), so the diagnostics window
   * ends here rather than lingering through the flyback pause. */
  Channel_DisableAll();
  CurrentSense_DiagDisable();
  CurrentSense_EndPulse();
  state_deadline_ms = HAL_GetTick() + FLYBACK_BLANKING_MS;
  channel_state = CHANNEL_STATE_FLYBACK;
}

void Channel_Task(void)
{
  uint32_t now = HAL_GetTick();

  /* Hard-timeout latched by the ISR takes precedence over everything. */
  if (hard_timeout_hit && (channel_state != CHANNEL_STATE_FAULT))
  {
    EnterFault();
    return;
  }

  /* Continuous safety-invariant check. */
  if (!Invariants_Hold())
  {
    EnterFault();
    return;
  }

  switch (channel_state)
  {
    case CHANNEL_STATE_SAFE:
      /* Idle. Nothing to do. */
      break;

    case CHANNEL_STATE_BREAK_BEFORE_MAKE:
      if (abort_requested)
      {
        /* Nothing is energised yet, return straight to safe. */
        Outputs_ForceSafeState();
        active_channel = 0U;
        abort_requested = false;
        channel_state = CHANNEL_STATE_SAFE;
        break;
      }
      if ((int32_t)(now - state_deadline_ms) >= 0)
      {
        if (!Channel_Select(active_channel))
        {
          EnterFault();
          break;
        }
        /* DIAG_EN is now asserted (inside Channel_Select()) but the load is
         * still off. Wait out DIAG_EN_SETTLE_MS before MASTER_SW_EN so the
         * PA15->DIAG_EN 10k/100k divider network and the TPS1H100's internal
         * diag-enable propagation have resolved (app_config.h). */
        state_deadline_ms = HAL_GetTick() + DIAG_EN_SETTLE_MS;
        channel_state = CHANNEL_STATE_DIAG_SETTLE;
      }
      break;

    case CHANNEL_STATE_DIAG_SETTLE:
      if (abort_requested)
      {
        /* Load never energised (MASTER_SW_EN still off): safe to unwind
         * straight back to SAFE, same as an abort during BREAK_BEFORE_MAKE. */
        CurrentSense_DiagDisable();
        CurrentSense_EndPulse();
        Outputs_ForceSafeState();
        active_channel = 0U;
        abort_requested = false;
        channel_state = CHANNEL_STATE_SAFE;
        break;
      }
      if ((int32_t)(now - state_deadline_ms) >= 0)
      {
        /* Arm the independent hard cutoff right before energising the load. */
        HardTimeout_Start();
        HAL_GPIO_WritePin(MASTER_SW_EN_GPIO_Port, MASTER_SW_EN_Pin, GPIO_PIN_SET);
        state_deadline_ms = HAL_GetTick() + pulse_duration_ms;
        channel_state = CHANNEL_STATE_PULSE_ACTIVE;
      }
      break;

    case CHANNEL_STATE_PULSE_ACTIVE:
      CurrentSense_Sample();
      if (CurrentSense_ActivePulseIsFaultLevel())
      {
        /* Fault-level SNS was just observed. End the energised portion now
         * through the normal flyback path so diagnostics keep the saturated
         * stats but the channel is not held on for the remaining test time. */
        abort_requested = false;
        BeginFlyback();
        break;
      }
      if (abort_requested || ((int32_t)(now - state_deadline_ms) >= 0))
      {
        abort_requested = false;
        BeginFlyback();
      }
      break;

    case CHANNEL_STATE_FLYBACK:
      if ((int32_t)(now - state_deadline_ms) >= 0)
      {
        HAL_GPIO_WritePin(MASTER_SW_EN_GPIO_Port, MASTER_SW_EN_Pin, GPIO_PIN_RESET);
        HAL_GPIO_WritePin(DIAG_EN_GPIO_Port, DIAG_EN_Pin, GPIO_PIN_RESET);
        HardTimeout_Stop();
        Outputs_ForceSafeState();
        active_channel = 0U;
        channel_state = CHANNEL_STATE_SAFE;
      }
      break;

    case CHANNEL_STATE_ABORTING:
      /* Reserved for future asynchronous abort handling. */
      BeginFlyback();
      break;

    case CHANNEL_STATE_FAULT:
    default:
      /* Remain latched until Channel_ClearFault(). */
      Outputs_EmergencyOff();
      break;
  }
}

/* ------------------------------------------------------------------------- */
/* Current-sense telemetry (plan Этап 15 / PR11)                              */
/* ------------------------------------------------------------------------- */

void Channel_GetLastPulseCurrentStats(CurrentSensePulseStats *out)
{
  CurrentSense_GetLastPulseStats(out);
}

uint16_t Channel_GetInstantCurrentMa(void)
{
  return CurrentSense_GetInstantMa();
}
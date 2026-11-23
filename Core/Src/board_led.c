#include "board_led.h"
#include "app_config.h"
#include "channel_output.h"
#include "channel_diagnostics.h"
#include "main.h"

#define ERROR_FAST_BLINK_MS (125U)

static GPIO_PinState LedState(bool on, GPIO_PinState active_level)
{
  return on ? active_level :
      ((active_level == GPIO_PIN_SET) ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

/* PB8 is GPIO. TIM17 provides the two PWM edges; TIM16 remains dedicated
 * to the independent lock cutoff. Use the lowest IRQ priority. */
static bool pwm_enabled;
static uint16_t duty;
static void SetDuty(uint16_t permille)
{
  duty = permille;
  TIM17->CCR1 = permille;
}
void TIM17_IRQHandler(void)
{
  TIM17->SR = 0;
  LED_STATUS_GPIO_Port->BSRR = TIM17->CNT < TIM17->CCR1 ?
      LED_STATUS_Pin : (uint32_t)LED_STATUS_Pin << 16;
}
void BoardLeds_Init(void)
{
  BoardLeds_AllOff();
}

void BoardLeds_AllOff(void)
{
  LedStatus_Set(false);
  LedError_Set(false);
}

void LedStatus_Set(bool on)
{
  if (pwm_enabled) { SetDuty(on ? 200U : 0U); return; }
  HAL_GPIO_WritePin(LED_STATUS_GPIO_Port, LED_STATUS_Pin,
      LedState(on, LED_STATUS_ACTIVE_LEVEL));
}

void LedError_Set(bool on)
{
  HAL_GPIO_WritePin(LED_ERROR_GPIO_Port, LED_ERROR_Pin,
      LedState(on, LED_ERROR_ACTIVE_LEVEL));
}

void BoardLeds_StartupBlink(void)
{
  /* Repeat the boot flash a few times so it is easy to catch visually and so
   * LED wiring/polarity can be confirmed on the bench. */
  for (uint32_t i = 0U; i < STARTUP_LED_BLINKS; i++)
  {
    LedStatus_Set(true);
    LedError_Set(true);
    HAL_Delay(STARTUP_LED_ON_MS);
    BoardLeds_AllOff();
    HAL_Delay(STARTUP_LED_OFF_MS);
  }
}

void LedStatus_Toggle(void)
{
  if (pwm_enabled) { LedStatus_Set(duty == 0U); return; }
  HAL_GPIO_TogglePin(LED_STATUS_GPIO_Port, LED_STATUS_Pin);
}

void BoardLeds_Task(bool pulse_active, bool error_active,
                    bool short_circuit, bool reset_required)
{
  static bool previous_pulse, previous_diag, diag_pattern, pulse_pattern, previous_fault;
  static uint32_t diag_start, pulse_start, fault_start;
  uint32_t now = HAL_GetTick();
  if (!pwm_enabled)
  {
    __HAL_RCC_TIM17_CLK_ENABLE();
    TIM17->PSC = HAL_RCC_GetPCLK1Freq()/1000000U - 1U;
    TIM17->ARR = 999U;
    TIM17->CCMR1 = TIM_CCMR1_OC1PE;
    SetDuty(10U);
    TIM17->EGR = TIM_EGR_UG;
    TIM17->SR = 0;
    TIM17->DIER = TIM_DIER_UIE | TIM_DIER_CC1IE;
    HAL_NVIC_SetPriority(TIM17_IRQn, 3, 0);
    HAL_NVIC_EnableIRQ(TIM17_IRQn);
    TIM17->CR1 = TIM_CR1_CEN;
    pwm_enabled = true;
  }
  bool diag = Diagnostics_IsBusy();
  if (diag && (!diag_pattern || now-diag_start >= 2000U))
  {
    diag_pattern = true;
    diag_start = now;
  }
  if (!diag && !previous_diag && pulse_active && !previous_pulse)
  {
    pulse_pattern = true;
    pulse_start = now;
  }
  previous_diag = diag;
  previous_pulse = pulse_active;
  bool fault = short_circuit || Channel_HasFault();
  if (fault && !previous_fault) fault_start = now;
  previous_fault = fault;
  /* A changed DIP value must never be used dynamically. Make the need for a
   * manual reset unmistakable and override every normal indication. */
  if (reset_required)
  {
    bool on = ((now / ERROR_FAST_BLINK_MS) & 1U) == 0U;
    LedStatus_Set(on);
    LedError_Set(on);
    return;
  }

  /* A CS/SNS saturation is the short-circuit indication and has priority over
   * all other ERROR reasons. It is intentionally fast and reset-sticky. */
  if (short_circuit)
  {
    LedError_Set(((now / ERROR_FAST_BLINK_MS) & 1U) == 0U);
  }
  else
  {
    LedError_Set(error_active);
  }

  uint32_t phase = now % 4000U;
  uint32_t rise = phase < 2000U ? phase : 4000U-phase;
  uint16_t light = 10U + (rise*rise)/80000U;
  if (pulse_pattern && now-pulse_start >= 320U) pulse_pattern = false;
  if (diag_pattern && !diag && now-diag_start >= 2000U) diag_pattern = false;
  if (fault)
  {
    phase = (now-fault_start)%2500U;
    light = phase < 500U && phase%200U < 100U ? 200U : 0U;
  }
  else if (diag_pattern && now-diag_start < 320U)
  {
    phase = now-diag_start;
    light = phase%180U < 80U ? 80U : 10U;
  }
  else if (pulse_pattern)
  {
    phase = now-pulse_start;
    rise = phase < 80U ? phase*3U : 320U-phase;
    light += (120U-light)*rise/240U;
  }
  SetDuty(light);
}
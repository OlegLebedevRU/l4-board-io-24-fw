#include "board_led.h"
#include "app_config.h"
#include "main.h"

#define ERROR_FAST_BLINK_MS (125U)

static GPIO_PinState LedState(bool on, GPIO_PinState active_level)
{
  return on ? active_level :
      ((active_level == GPIO_PIN_SET) ? GPIO_PIN_RESET : GPIO_PIN_SET);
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
  HAL_GPIO_TogglePin(LED_STATUS_GPIO_Port, LED_STATUS_Pin);
}

void BoardLeds_Task(bool pulse_active, bool error_active,
                    bool short_circuit, bool reset_required)
{
  static uint32_t last_ms = 0U;
  static bool heartbeat_on = false;
  uint32_t now = HAL_GetTick();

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

  /* During an actual power pulse STATUS is continuously on; otherwise retain
   * the existing visible-alive heartbeat. */
  if (pulse_active)
  {
    LedStatus_Set(true);
    return;
  }

  if ((uint32_t)(now - last_ms) >= STATUS_HEARTBEAT_MS)
  {
    last_ms = now;
    heartbeat_on = !heartbeat_on;
  }
  LedStatus_Set(heartbeat_on);
}

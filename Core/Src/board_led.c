#include "board_led.h"
#include "app_config.h"
#include "main.h"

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

void BoardLeds_Task(void)
{
  /* Continuous "alive/ready" heartbeat on LED_STATUS so the board is visibly
   * running even when idle. Period ~1 Hz (500 ms on / 500 ms off). */
  static uint32_t last_ms = 0U;
  uint32_t now = HAL_GetTick();
  if ((now - last_ms) >= STATUS_HEARTBEAT_MS)
  {
    last_ms = now;
    LedStatus_Toggle();
  }
}

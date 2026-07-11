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
  LedStatus_Set(true);
  LedError_Set(true);
  HAL_Delay(STARTUP_LED_ON_MS);
  BoardLeds_AllOff();
  HAL_Delay(STARTUP_LED_OFF_MS);
}

#include "test_button.h"
#include "app_config.h"
#include "main.h"

typedef enum
{
  TEST_BUTTON_WAIT_RELEASE,
  TEST_BUTTON_ARMED
} TestButtonState;

static GPIO_PinState candidate_state;
static GPIO_PinState stable_state;
static uint32_t candidate_since_ms;
static bool pressed_event;
static TestButtonState button_state;

static GPIO_PinState TestButton_Read(void)
{
  return HAL_GPIO_ReadPin(TEST_N_GPIO_Port, TEST_N_Pin);
}

void TestButton_Init(void)
{
  candidate_state = TestButton_Read();
  stable_state = (candidate_state == GPIO_PIN_SET) ? GPIO_PIN_RESET : GPIO_PIN_SET;
  candidate_since_ms = HAL_GetTick();
  pressed_event = false;
  button_state = TEST_BUTTON_WAIT_RELEASE;
}

void TestButton_Task(void)
{
  GPIO_PinState sampled_state = TestButton_Read();
  uint32_t now_ms = HAL_GetTick();

  if (sampled_state != candidate_state)
  {
    candidate_state = sampled_state;
    candidate_since_ms = now_ms;
  }

  if ((candidate_state != stable_state) &&
      ((uint32_t)(now_ms - candidate_since_ms) >= TEST_DEBOUNCE_MS))
  {
    stable_state = candidate_state;

    if ((button_state == TEST_BUTTON_WAIT_RELEASE) &&
        (stable_state == GPIO_PIN_SET))
    {
      button_state = TEST_BUTTON_ARMED;
    }
    else if ((button_state == TEST_BUTTON_ARMED) &&
             (stable_state == GPIO_PIN_RESET))
    {
      pressed_event = true;
      button_state = TEST_BUTTON_WAIT_RELEASE;
    }
  }
}

bool TestButton_GetPressedEvent(void)
{
  bool event = pressed_event;

  pressed_event = false;
  return event;
}

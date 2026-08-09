#include "local_test.h"

#include "app_config.h"
#include "channel_map.h"
#include "channel_output.h"

typedef enum
{
  LOCAL_TEST_IDLE = 0,
  LOCAL_TEST_WAIT_PULSE
} LocalTestState;

static LocalTestState state;
static uint8_t current_channel;

void LocalTest_Init(void)
{
  state = LOCAL_TEST_IDLE;
  current_channel = 0U;
}

bool LocalTest_Start(void)
{
  if ((state != LOCAL_TEST_IDLE) || (Channel_GetState() != CHANNEL_STATE_SAFE) ||
      Channel_HasFault())
  {
    return false;
  }

  if (Channel_Start(CHANNEL_PHYSICAL_MIN, LOCK_PULSE_MS) != CHANNEL_OK)
  {
    return false;
  }

  current_channel = CHANNEL_PHYSICAL_MIN;
  state = LOCAL_TEST_WAIT_PULSE;
  return true;
}

void LocalTest_Task(void)
{
  if (state != LOCAL_TEST_WAIT_PULSE)
  {
    return;
  }

  if (Channel_GetState() == CHANNEL_STATE_FAULT)
  {
    state = LOCAL_TEST_IDLE;
    return;
  }

  if (Channel_GetState() != CHANNEL_STATE_SAFE)
  {
    return;
  }

  if (current_channel >= CHANNEL_PHYSICAL_MAX)
  {
    state = LOCAL_TEST_IDLE;
    return;
  }

  current_channel++;
  if (Channel_Start(current_channel, LOCK_PULSE_MS) != CHANNEL_OK)
  {
    state = LOCAL_TEST_IDLE;
  }
}

void LocalTest_Cancel(void)
{
  state = LOCAL_TEST_IDLE;
}

bool LocalTest_IsBusy(void)
{
  return state != LOCAL_TEST_IDLE;
}

#include "dip_address.h"
#include "board_pins.h"

/*
 * Electrical polarity of the DIP inputs.
 *
 * ASSUMPTION (verify against the final schematic): each DIP switch shorts the
 * MCU pin to GND when ON, with an external pull-up to +3V3, so a closed switch
 * reads LOW and represents a logical 1. Flip this single macro if the board
 * uses the opposite wiring. Kept centralized so polarity knowledge lives in
 * exactly one place.
 */
#define DIP_BIT_ON_LEVEL            GPIO_PIN_RESET

/* Startup consistency filter: require a settled reading before latching. */
#define DIP_SAMPLE_COUNT           (6U)
#define DIP_SAMPLE_INTERVAL_MS     (2U)
#define DIP_REQUIRED_STABLE        (4U)

static uint8_t dip_raw = 0U;      /* 0..15 */
static bool    dip_latched = false;
static uint8_t runtime_candidate = 0U;
static uint8_t runtime_stable_count = 0U;
static bool    reset_required = false;

static uint8_t Dip_ReadNibble(void)
{
  uint8_t value = 0U;

  if (HAL_GPIO_ReadPin(DIP_ADDR0_BOARD_GPIO_Port, DIP_ADDR0_BOARD_Pin) == DIP_BIT_ON_LEVEL)
  {
    value |= 0x01U;
  }
  if (HAL_GPIO_ReadPin(DIP_ADDR1_BOARD_GPIO_Port, DIP_ADDR1_BOARD_Pin) == DIP_BIT_ON_LEVEL)
  {
    value |= 0x02U;
  }
  if (HAL_GPIO_ReadPin(DIP_ADDR2_BOARD_GPIO_Port, DIP_ADDR2_BOARD_Pin) == DIP_BIT_ON_LEVEL)
  {
    value |= 0x04U;
  }
  if (HAL_GPIO_ReadPin(DIP_ADDR3_BOARD_GPIO_Port, DIP_ADDR3_BOARD_Pin) == DIP_BIT_ON_LEVEL)
  {
    value |= 0x08U;
  }

  return value;
}

void DipAddress_Init(void)
{
  uint8_t candidate = Dip_ReadNibble();
  uint8_t stable_count = 1U;
  uint8_t i;

  /* Sample several times; latch a value only after it repeats consistently. */
  for (i = 1U; i < DIP_SAMPLE_COUNT; i++)
  {
    uint8_t sample;

    HAL_Delay(DIP_SAMPLE_INTERVAL_MS);
    sample = Dip_ReadNibble();

    if (sample == candidate)
    {
      stable_count++;
      if (stable_count >= DIP_REQUIRED_STABLE)
      {
        break;
      }
    }
    else
    {
      candidate = sample;
      stable_count = 1U;
    }
  }

  dip_raw = (uint8_t)(candidate & 0x0FU);
  runtime_candidate = dip_raw;
  runtime_stable_count = 0U;
  reset_required = false;
  dip_latched = true;
}

uint8_t DipAddress_GetRaw(void)
{
  return dip_raw;
}

uint8_t DipAddress_GetNodeAddress(void)
{
  return dip_raw;
}

bool DipAddress_IsLatched(void)
{
  return dip_latched;
}

void DipAddress_Task(void)
{
  uint8_t sample;

  if (!dip_latched || reset_required)
  {
    return;
  }

  sample = Dip_ReadNibble();
  if (sample == dip_raw)
  {
    runtime_candidate = sample;
    runtime_stable_count = 0U;
    return;
  }

  if (sample != runtime_candidate)
  {
    runtime_candidate = sample;
    runtime_stable_count = 1U;
  }
  else if (runtime_stable_count < DIP_REQUIRED_STABLE)
  {
    runtime_stable_count++;
  }

  if (runtime_stable_count >= DIP_REQUIRED_STABLE)
  {
    reset_required = true;
  }
}

bool DipAddress_ResetRequired(void)
{
  return reset_required;
}

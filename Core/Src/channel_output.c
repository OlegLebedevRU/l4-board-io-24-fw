#include "channel_output.h"
#include "app_config.h"
#include "board_pins.h"

#define PHYSICAL_CHANNEL_MIN        (1U)
#define PHYSICAL_CHANNEL_MAX        (24U)
#define LOW_DECODER_CHANNEL_MAX     (12U)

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

void Outputs_InitSafe(void)
{
  Outputs_ForceSafeState();
  Decoder_SetAddress(0U);
}

bool Channel_Select(uint8_t physical_channel)
{
  uint8_t decoder_address;

  Channel_DisableAll();
  HAL_GPIO_WritePin(MASTER_SW_EN_GPIO_Port, MASTER_SW_EN_Pin, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(DIAG_EN_GPIO_Port, DIAG_EN_Pin, GPIO_PIN_RESET);

  if ((physical_channel < PHYSICAL_CHANNEL_MIN) ||
      (physical_channel > PHYSICAL_CHANNEL_MAX))
  {
    Outputs_ForceSafeState();
    return false;
  }

  decoder_address = (physical_channel - 1U) % LOW_DECODER_CHANNEL_MAX;
  Decoder_SetAddress(decoder_address);

  if (physical_channel <= LOW_DECODER_CHANNEL_MAX)
  {
    HAL_GPIO_WritePin(EN_LO_GPIO_Port, EN_LO_Pin, GPIO_PIN_RESET);
  }
  else
  {
    HAL_GPIO_WritePin(EN_HI_GPIO_Port, EN_HI_Pin, GPIO_PIN_RESET);
  }

  return true;
}

bool Channel_Pulse(uint8_t physical_channel, uint32_t duration_ms)
{
  uint32_t bounded_duration_ms = duration_ms;
  bool selected;

  Outputs_ForceSafeState();
  HAL_Delay(BREAK_BEFORE_MAKE_MS);

  selected = Channel_Select(physical_channel);
  if (!selected)
  {
    Outputs_ForceSafeState();
    return false;
  }

  if (bounded_duration_ms > HARD_SAFETY_LIMIT_MS)
  {
    bounded_duration_ms = HARD_SAFETY_LIMIT_MS;
  }

  HAL_GPIO_WritePin(MASTER_SW_EN_GPIO_Port, MASTER_SW_EN_Pin, GPIO_PIN_SET);
  HAL_Delay(bounded_duration_ms);

  /* The channel is off before the flyback pause and master-switch shutdown. */
  Channel_DisableAll();
  HAL_Delay(FLYBACK_BLANKING_MS);
  HAL_GPIO_WritePin(MASTER_SW_EN_GPIO_Port, MASTER_SW_EN_Pin, GPIO_PIN_RESET);
  Outputs_ForceSafeState();

  return true;
}

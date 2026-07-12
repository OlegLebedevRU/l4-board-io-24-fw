#include "channel_map.h"
#include <stddef.h>

#define LOW_DECODER_CHANNEL_MAX     (12U)

bool Channel_Map(uint8_t physical_channel,
                 ChannelDecoder *decoder,
                 uint8_t *decoder_address)
{
  if ((decoder == NULL) || (decoder_address == NULL))
  {
    return false;
  }

  if ((physical_channel < CHANNEL_PHYSICAL_MIN) ||
      (physical_channel > CHANNEL_PHYSICAL_MAX))
  {
    return false;
  }

  if (physical_channel <= LOW_DECODER_CHANNEL_MAX)
  {
    *decoder = CHANNEL_DECODER_LOW;
    *decoder_address = (uint8_t)(physical_channel - 1U);
  }
  else
  {
    *decoder = CHANNEL_DECODER_HIGH;
    *decoder_address = (uint8_t)(physical_channel - 13U);
  }

  return true;
}

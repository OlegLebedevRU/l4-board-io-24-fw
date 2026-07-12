#ifndef CHANNEL_MAP_H
#define CHANNEL_MAP_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Pure physical-channel -> decoder mapping. Intentionally free of any HAL or
 * hardware dependency so it can be unit tested on a host and remains the single
 * source of truth for the 1..24 numbering.
 *
 * physical channel 1..12  -> decoder LOW  (EN_LO), address = channel - 1
 * physical channel 13..24 -> decoder HIGH (EN_HI), address = channel - 13
 * valid decoder addresses  : 0..11
 */

#define CHANNEL_PHYSICAL_MIN        (1U)
#define CHANNEL_PHYSICAL_MAX        (24U)
#define CHANNEL_DECODER_ADDR_MAX    (11U)

typedef enum
{
  CHANNEL_DECODER_LOW = 0,   /* EN_LO active, channels 1..12  */
  CHANNEL_DECODER_HIGH = 1   /* EN_HI active, channels 13..24 */
} ChannelDecoder;

/*
 * Map a public physical channel (1..24) to its decoder and 4-bit address.
 * Returns false for out-of-range channels or NULL outputs, leaving the
 * caller responsible for keeping the power path safe.
 */
bool Channel_Map(uint8_t physical_channel,
                 ChannelDecoder *decoder,
                 uint8_t *decoder_address);

#endif /* CHANNEL_MAP_H */

/*
 * Host-side unit test for the pure channel map (no HAL dependency).
 *
 * Build & run on the host, e.g.:
 *   gcc -I../Core/Inc ../Core/Src/channel_map.c test_channel_map.c -o test_channel_map
 *   ./test_channel_map
 *
 * Exit code 0 = all cases passed; non-zero = failure count.
 */
#include "channel_map.h"
#include <stdio.h>

static int failures = 0;

static void expect_valid(uint8_t ch, ChannelDecoder exp_dec, uint8_t exp_addr)
{
  ChannelDecoder dec = (ChannelDecoder)0xFF;
  uint8_t addr = 0xFFU;
  bool ok = Channel_Map(ch, &dec, &addr);

  if (!ok || (dec != exp_dec) || (addr != exp_addr))
  {
    printf("FAIL ch=%u: ok=%d dec=%d addr=%u (expected dec=%d addr=%u)\n",
           ch, ok, dec, addr, exp_dec, exp_addr);
    failures++;
  }
  else
  {
    printf("ok   ch=%2u -> %s addr=%u\n", ch,
           (dec == CHANNEL_DECODER_LOW) ? "LO" : "HI", addr);
  }
}

static void expect_invalid(uint8_t ch)
{
  ChannelDecoder dec = (ChannelDecoder)0xFF;
  uint8_t addr = 0xFFU;
  bool ok = Channel_Map(ch, &dec, &addr);

  if (ok)
  {
    printf("FAIL ch=%u: accepted an invalid channel\n", ch);
    failures++;
  }
  else
  {
    printf("ok   ch=%3u -> rejected\n", ch);
  }
}

int main(void)
{
  /* Mandatory boundary / representative channels. */
  expect_valid(1U,  CHANNEL_DECODER_LOW,  0U);
  expect_valid(2U,  CHANNEL_DECODER_LOW,  1U);   /* critical: ch2 -> addr 1 */
  expect_valid(11U, CHANNEL_DECODER_LOW,  10U);
  expect_valid(12U, CHANNEL_DECODER_LOW,  11U);
  expect_valid(13U, CHANNEL_DECODER_HIGH, 0U);
  expect_valid(14U, CHANNEL_DECODER_HIGH, 1U);
  expect_valid(23U, CHANNEL_DECODER_HIGH, 10U);
  expect_valid(24U, CHANNEL_DECODER_HIGH, 11U);

  /* Mandatory invalid values. */
  expect_invalid(0U);
  expect_invalid(25U);
  expect_invalid(255U);

  /* Exhaustive 1..24 address range check. */
  for (uint8_t ch = 1U; ch <= 24U; ch++)
  {
    ChannelDecoder dec;
    uint8_t addr;
    if (!Channel_Map(ch, &dec, &addr) || (addr > CHANNEL_DECODER_ADDR_MAX))
    {
      printf("FAIL ch=%u: address out of 0..11 range\n", ch);
      failures++;
    }
  }

  if (failures == 0)
  {
    printf("\nALL CHANNEL-MAP TESTS PASSED\n");
  }
  else
  {
    printf("\n%d TEST(S) FAILED\n", failures);
  }
  return failures;
}

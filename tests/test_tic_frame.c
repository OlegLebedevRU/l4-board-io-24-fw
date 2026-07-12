/*
 * Host-side unit test for the pure TIC10024-Q1 SPI frame primitives (no HAL).
 *
 * Build & run on the host, e.g.:
 *   gcc -I../Core/Inc ../Core/Src/tic_frame.c test_tic_frame.c -o test_tic_frame
 *   ./test_tic_frame
 *
 * Exit code 0 = all cases passed; non-zero = failure count.
 */
#include "tic10x24.h"
#include <stdio.h>

static int failures = 0;

static unsigned popcount32(uint32_t v)
{
  unsigned c = 0U;
  while (v) { v &= (v - 1U); c++; }
  return c;
}

static void expect(const char *name, uint32_t got, uint32_t exp)
{
  if (got != exp)
  {
    printf("FAIL %-24s got=0x%08lX exp=0x%08lX\n", name,
           (unsigned long)got, (unsigned long)exp);
    failures++;
  }
  else
  {
    printf("ok   %-24s = 0x%08lX\n", name, (unsigned long)got);
  }
}

int main(void)
{
  /* Every built frame must have odd total parity over all 32 bits. */
  const uint8_t addrs[] = {0x01, 0x02, 0x1A, 0x1B, 0x05, 0x24, 0x3F, 0x00};
  const uint32_t datas[] = {0x000000, 0x00FFFFFF, 0x000001, 0x123456,
                            0xAAAAAA, 0x555555, 0x800000, 0x000002};

  for (unsigned i = 0; i < sizeof(addrs) / sizeof(addrs[0]); i++)
  {
    for (int w = 0; w < 2; w++)
    {
      uint32_t f = Tic_BuildFrame(w != 0, addrs[i], datas[i]);
      if ((popcount32(f) & 1U) == 0U)
      {
        printf("FAIL parity even: w=%d addr=0x%02X data=0x%06lX frame=0x%08lX\n",
               w, addrs[i], (unsigned long)datas[i], (unsigned long)f);
        failures++;
      }
    }
  }

  /* Field placement: R/W bit, 6-bit address, 24-bit data. */
  {
    uint32_t rd = Tic_BuildFrame(false, 0x02, 0x000000);
    expect("read INT_STAT R/W", (rd >> 31) & 1U, 0U);
    expect("read INT_STAT addr", (rd >> 25) & 0x3FU, 0x02U);
    expect("read INT_STAT data", (rd >> 1) & 0xFFFFFFU, 0x000000U);

    uint32_t wr = Tic_BuildFrame(true, 0x1B, 0x00FFFFFF);
    expect("write IN_EN R/W", (wr >> 31) & 1U, 1U);
    expect("write IN_EN addr", (wr >> 25) & 0x3FU, 0x1BU);
    expect("write IN_EN data", (wr >> 1) & 0xFFFFFFU, 0x00FFFFFFU);
  }

  /* Odd-parity helper: input has bit0=0. */
  expect("parity of 0", Tic_OddParityBit(0x00000000U), 1U); /* need 1 one */
  expect("parity two ones", Tic_OddParityBit((1U << 31) | (1U << 5)), 1U);
  expect("parity one one", Tic_OddParityBit(1U << 31), 0U);

  /* CCITT-16 known-answer vector: "123456789" -> 0x29B1. */
  {
    const uint8_t msg[] = "123456789";
    uint16_t crc = Tic_CrcCcitt(msg, 9U);
    expect("CCITT-16 check", crc, 0x29B1U);
  }

  if (failures == 0)
  {
    printf("\nALL TIC-FRAME TESTS PASSED\n");
  }
  else
  {
    printf("\n%d TEST(S) FAILED\n", failures);
  }
  return failures;
}

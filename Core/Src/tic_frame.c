#include "tic10x24.h"

/*
 * Pure, HAL-free TIC10024-Q1 SPI protocol primitives. Kept in a separate
 * translation unit so they can be compiled and unit-tested on the host without
 * any STM32 HAL dependency (see tests/test_tic_frame.c).
 *
 * Contract: docs/tic10024-spi-contract.md.
 */

static uint32_t tic_frame_popcount(uint32_t v)
{
  uint32_t c = 0U;
  while (v)
  {
    v &= (v - 1U);
    c++;
  }
  return c;
}

uint32_t Tic_OddParityBit(uint32_t frame_without_parity)
{
  /* Odd parity: the total number of 1s in the 32-bit word must be odd. bit0 is
   * 0 in the input, so choose the parity bit to make the overall count odd. */
  return ((tic_frame_popcount(frame_without_parity) & 1U) == 0U) ? 1U : 0U;
}

uint32_t Tic_BuildFrame(bool write, uint8_t addr6, uint32_t data24)
{
  uint32_t frame = 0U;
  frame |= (write ? 1UL : 0UL) << 31;             /* bit31: R/W            */
  frame |= ((uint32_t)(addr6 & 0x3FU)) << 25;     /* bits30..25: address   */
  frame |= (data24 & 0x00FFFFFFUL) << 1;          /* bits24..1: data       */
  frame |= Tic_OddParityBit(frame);               /* bit0: odd parity      */
  return frame;
}

uint16_t Tic_CrcCcitt(const uint8_t *data, uint32_t len)
{
  /* CCITT-16: poly 0x1021, init 0xFFFF, no input/output reflection, xorout 0. */
  uint16_t crc = 0xFFFFU;
  for (uint32_t i = 0U; i < len; i++)
  {
    crc ^= (uint16_t)((uint16_t)data[i] << 8);
    for (uint8_t b = 0U; b < 8U; b++)
    {
      if (crc & 0x8000U)
      {
        crc = (uint16_t)((crc << 1) ^ 0x1021U);
      }
      else
      {
        crc = (uint16_t)(crc << 1);
      }
    }
  }
  return crc;
}

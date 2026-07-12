#include "crc16.h"

uint16_t Crc16_Modbus(const uint8_t *data, uint32_t length)
{
  uint16_t crc = 0xFFFFU;

  if (data == 0)
  {
    return crc;
  }

  for (uint32_t i = 0U; i < length; i++)
  {
    crc ^= (uint16_t)data[i];
    for (uint8_t bit = 0U; bit < 8U; bit++)
    {
      if ((crc & 0x0001U) != 0U)
      {
        crc = (uint16_t)((crc >> 1) ^ 0xA001U);
      }
      else
      {
        crc = (uint16_t)(crc >> 1);
      }
    }
  }

  return crc;
}

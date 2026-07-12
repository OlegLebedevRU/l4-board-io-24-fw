#ifndef CRC16_H
#define CRC16_H

#include <stdint.h>

/*
 * Modbus RTU CRC-16 (polynomial 0xA001, init 0xFFFF, reflected, no final xor).
 * HAL-free so it can be unit tested on a host. The 16-bit result is transmitted
 * low byte first on the wire (see Crc16_AppendLE / Crc16_CheckLE).
 */
uint16_t Crc16_Modbus(const uint8_t *data, uint32_t length);

#endif /* CRC16_H */

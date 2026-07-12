#ifndef DIP_ADDRESS_H
#define DIP_ADDRESS_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Node-address DIP switch (DIP_ADDR0..3). Sampled once at startup with a
 * consistency filter and latched until the next reset. The address is never
 * changed dynamically during operation (plan Этап 10).
 *
 * Raw value  : 0..15  (DIP0 = bit0 ... DIP3 = bit3)
 * Node addr  : 1..16  (raw + 1)
 */

void DipAddress_Init(void);

/* Latched raw switch value, 0..15. */
uint8_t DipAddress_GetRaw(void);

/* Latched node address, 1..16. */
uint8_t DipAddress_GetNodeAddress(void);

/* True once DipAddress_Init() has captured a stable value. */
bool DipAddress_IsLatched(void);

#endif /* DIP_ADDRESS_H */

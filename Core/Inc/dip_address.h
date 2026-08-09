#ifndef DIP_ADDRESS_H
#define DIP_ADDRESS_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Node-address DIP switch (DIP_ADDR0..3). Sampled once at startup with a
 * consistency filter and latched until the next reset. A stable runtime
 * change is detected, but never adopted: the application must enter its
 * reset-required safe mode rather than changing identity while running.
 *
 * Raw value  : 0..15  (DIP0 = bit0 ... DIP3 = bit3)
 * Modbus addr: 0..15  (identical to raw; 0 selects local-only mode)
 */

void DipAddress_Init(void);

/* Latched raw switch value, 0..15. */
uint8_t DipAddress_GetRaw(void);

/* Latched Modbus address, 0..15 (identical to the DIP value). */
uint8_t DipAddress_GetNodeAddress(void);

/* True once DipAddress_Init() has captured a stable value. */
bool DipAddress_IsLatched(void);

/* Call periodically from the main loop. True after a different DIP value has
 * remained stable long enough; this flag remains set until reset. */
void DipAddress_Task(void);
bool DipAddress_ResetRequired(void);

#endif /* DIP_ADDRESS_H */

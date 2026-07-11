#ifndef CHANNEL_OUTPUT_H
#define CHANNEL_OUTPUT_H

#include <stdbool.h>
#include <stdint.h>

void Outputs_InitSafe(void);
void Outputs_ForceSafeState(void);
void Channel_DisableAll(void);
bool Channel_Select(uint8_t physical_channel);
bool Channel_Pulse(uint8_t physical_channel, uint32_t duration_ms);

#endif /* CHANNEL_OUTPUT_H */

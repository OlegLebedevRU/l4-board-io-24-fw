#ifndef RS485_FRAME_H
#define RS485_FRAME_H

#include <stdbool.h>
#include <stdint.h>

#define RS485_MAX_FRAME_LENGTH           (256U)

typedef struct
{
  uint8_t bytes[RS485_MAX_FRAME_LENGTH];
  uint16_t length;
  bool complete;
  bool discard_until_gap;
} Rs485FrameAssembler;

void Rs485Frame_Init(Rs485FrameAssembler *assembler);
bool Rs485Frame_Append(Rs485FrameAssembler *assembler, uint8_t byte);
/* Ends a T3.5 silence interval; overflowed partial data is discarded. */
void Rs485Frame_EndGap(Rs485FrameAssembler *assembler);
bool Rs485Frame_CopyComplete(const Rs485FrameAssembler *assembler,
                             uint8_t *data,
                             uint16_t capacity,
                             uint16_t *length);
void Rs485Frame_Consume(Rs485FrameAssembler *assembler);

#endif /* RS485_FRAME_H */

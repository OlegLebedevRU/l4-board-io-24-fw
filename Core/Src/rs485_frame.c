#include "rs485_frame.h"

#include <string.h>

void Rs485Frame_Init(Rs485FrameAssembler *assembler)
{
  if (assembler != NULL)
  {
    (void)memset(assembler, 0, sizeof(*assembler));
  }
}

bool Rs485Frame_Append(Rs485FrameAssembler *assembler, uint8_t byte)
{
  if ((assembler == NULL) || assembler->complete || assembler->discard_until_gap)
  {
    return false;
  }

  if (assembler->length >= RS485_MAX_FRAME_LENGTH)
  {
    assembler->discard_until_gap = true;
    return false;
  }

  assembler->bytes[assembler->length] = byte;
  assembler->length++;
  return true;
}

void Rs485Frame_EndGap(Rs485FrameAssembler *assembler)
{
  if (assembler == NULL)
  {
    return;
  }

  if (assembler->discard_until_gap)
  {
    Rs485Frame_Init(assembler);
  }
  else if (assembler->length != 0U)
  {
    assembler->complete = true;
  }
}

bool Rs485Frame_CopyComplete(const Rs485FrameAssembler *assembler,
                             uint8_t *data,
                             uint16_t capacity,
                             uint16_t *length)
{
  if ((assembler == NULL) || (length == NULL) || !assembler->complete)
  {
    return false;
  }

  *length = assembler->length;
  if ((data == NULL) || (capacity < assembler->length))
  {
    return false;
  }

  (void)memcpy(data, assembler->bytes, assembler->length);
  return true;
}

void Rs485Frame_Consume(Rs485FrameAssembler *assembler)
{
  Rs485Frame_Init(assembler);
}

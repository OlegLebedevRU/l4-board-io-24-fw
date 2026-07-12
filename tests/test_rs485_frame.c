/*
 * Host-side unit test for Modbus-RTU frame assembly (no HAL dependency).
 *
 * Build & run from tests/, e.g.:
 *   gcc -I../Core/Inc ../Core/Src/rs485_frame.c test_rs485_frame.c -o test_rs485_frame
 *   ./test_rs485_frame
 */
#include "rs485_frame.h"

#include <stdio.h>

static int failures;

static void expect_bool(const char *name, bool got, bool expected)
{
  if (got != expected)
  {
    printf("FAIL %-30s got=%d expected=%d\n", name, (int)got, (int)expected);
    failures++;
  }
  else
  {
    printf("ok   %-30s = %d\n", name, (int)got);
  }
}

static void expect_u16(const char *name, uint16_t got, uint16_t expected)
{
  if (got != expected)
  {
    printf("FAIL %-30s got=%u expected=%u\n", name, got, expected);
    failures++;
  }
  else
  {
    printf("ok   %-30s = %u\n", name, got);
  }
}

int main(void)
{
  Rs485FrameAssembler assembler;
  uint8_t frame[RS485_MAX_FRAME_LENGTH];
  uint16_t length = 0U;

  Rs485Frame_Init(&assembler);
  expect_bool("append address", Rs485Frame_Append(&assembler, 0x05U), true);
  expect_bool("append function", Rs485Frame_Append(&assembler, 0x03U), true);
  expect_bool("not complete before T3.5", Rs485Frame_CopyComplete(&assembler, frame, sizeof(frame), &length), false);
  Rs485Frame_EndGap(&assembler);
  expect_bool("complete after T3.5", Rs485Frame_CopyComplete(&assembler, frame, sizeof(frame), &length), true);
  expect_u16("two-byte length", length, 2U);
  expect_bool("address retained", frame[0] == 0x05U, true);
  expect_bool("function retained", frame[1] == 0x03U, true);
  expect_bool("cannot append complete", Rs485Frame_Append(&assembler, 0x00U), false);
  expect_bool("small caller buffer rejected", Rs485Frame_CopyComplete(&assembler, frame, 1U, &length), false);
  expect_u16("reported needed capacity", length, 2U);
  Rs485Frame_Consume(&assembler);
  expect_bool("consumed frame unavailable", Rs485Frame_CopyComplete(&assembler, frame, sizeof(frame), &length), false);

  Rs485Frame_Init(&assembler);
  for (uint16_t i = 0U; i < RS485_MAX_FRAME_LENGTH; i++)
  {
    if (!Rs485Frame_Append(&assembler, (uint8_t)i))
    {
      printf("FAIL append at %u\n", i);
      failures++;
      break;
    }
  }
  expect_bool("overflow byte rejected", Rs485Frame_Append(&assembler, 0xFFU), false);
  Rs485Frame_EndGap(&assembler);
  expect_bool("overflow frame discarded", Rs485Frame_CopyComplete(&assembler, frame, sizeof(frame), &length), false);
  expect_u16("overflow state reset", assembler.length, 0U);

  expect_bool("null assembler rejected", Rs485Frame_Append(NULL, 0U), false);
  expect_bool("null frame copy rejected", Rs485Frame_CopyComplete(NULL, frame, sizeof(frame), &length), false);

  if (failures == 0)
  {
    printf("\nALL RS485-FRAME TESTS PASSED\n");
  }
  else
  {
    printf("\n%d TEST(S) FAILED\n", failures);
  }
  return failures;
}

/*
 * Host-side unit test for the pure DI service (no HAL).
 *
 * Build & run on the host, e.g.:
 *   gcc -I../Core/Inc ../Core/Src/di_service.c test_di_service.c -o test_di_service
 *   ./test_di_service
 *
 * Exit code 0 = all cases passed; non-zero = failure count.
 */
#include "di_service.h"
#include <stdio.h>

static int failures = 0;

static void expect_u32(const char *name, uint32_t got, uint32_t exp)
{
  if (got != exp)
  {
    printf("FAIL %-28s got=0x%08lX exp=0x%08lX\n", name,
           (unsigned long)got, (unsigned long)exp);
    failures++;
  }
  else
  {
    printf("ok   %-28s = 0x%08lX\n", name, (unsigned long)got);
  }
}

static void expect_bool(const char *name, bool got, bool exp)
{
  if (got != exp)
  {
    printf("FAIL %-28s got=%d exp=%d\n", name, (int)got, (int)exp);
    failures++;
  }
  else
  {
    printf("ok   %-28s = %d\n", name, (int)got);
  }
}

int main(void)
{
  DiEvent ev;
  bool level;

  /* Fresh service is invalid and produces no events on update. */
  DiService_Init();
  expect_bool("init invalid", DiService_IsValid(), false);
  expect_u32("update while invalid", DiService_Update(0x000001UL, 10U), 0U);
  expect_u32("no events while invalid", DiService_PendingEvents(), 0U);

  /* Snapshot makes it valid and does not emit events. */
  DiService_ApplySnapshot(0x000000UL, 100U);
  expect_bool("valid after snapshot", DiService_IsValid(), true);
  expect_u32("snapshot emits no events", DiService_PendingEvents(), 0U);

  /* Numbering: DI 1 <-> bit0, DI 24 <-> bit23. */
  DiService_ApplySnapshot((1UL << 0) | (1UL << 23), 100U);
  expect_bool("DI1 high", (DiService_GetChannel(1U, &level), level), true);
  expect_bool("DI24 high", (DiService_GetChannel(24U, &level), level), true);
  expect_bool("DI2 low", (DiService_GetChannel(2U, &level), level), false);
  expect_bool("DI0 rejected", DiService_GetChannel(0U, &level), false);
  expect_bool("DI25 rejected", DiService_GetChannel(25U, &level), false);

  /* Change of two inputs in one update = one event covering both. */
  DiService_Init();
  DiService_ApplySnapshot(0x000000UL, 0U);
  uint32_t changed = DiService_Update((1UL << 3) | (1UL << 4), 5U);
  expect_u32("changed mask", changed, (1UL << 3) | (1UL << 4));
  expect_u32("one event", DiService_PendingEvents(), 1U);
  expect_u32("sequence bumped", DiService_LastSequence(), 1U);
  expect_bool("peek ok", DiService_PeekEvent(0U, &ev), true);
  expect_u32("event seq", ev.sequence, 1U);
  expect_u32("event ts", ev.timestamp_ms, 5U);
  expect_u32("event changed", ev.changed_mask, (1UL << 3) | (1UL << 4));
  expect_u32("event levels", ev.level_mask, (1UL << 3) | (1UL << 4));

  /* No-op update produces nothing. */
  expect_u32("noop update", DiService_Update((1UL << 3) | (1UL << 4), 6U), 0U);
  expect_u32("still one event", DiService_PendingEvents(), 1U);

  /* Peek is non-destructive; only Ack removes events. */
  expect_bool("peek again", DiService_PeekEvent(0U, &ev), true);
  expect_u32("ack removes 1", DiService_AckThrough(1U), 1U);
  expect_u32("empty after ack", DiService_PendingEvents(), 0U);

  /* Cumulative changed bitmap accumulates and clears explicitly. */
  DiService_Init();
  DiService_ApplySnapshot(0x000000UL, 0U);
  (void)DiService_Update(1UL << 0, 1U);
  (void)DiService_Update((1UL << 0) | (1UL << 1), 2U);
  expect_u32("cumulative changed", DiService_GetChangedMask(),
             (1UL << 0) | (1UL << 1));
  DiService_ClearChangedMask();
  expect_u32("changed cleared", DiService_GetChangedMask(), 0U);

  /* Overflow: push CAPACITY+2 distinct events, expect overflow counted and the
   * oldest dropped. Toggle bit0 each step so every update is a real change. */
  DiService_Init();
  DiService_ApplySnapshot(0x000000UL, 0U);
  {
    uint32_t level_mask = 0U;
    uint32_t steps = DI_EVENT_CAPACITY + 2U;
    for (uint32_t i = 0U; i < steps; i++)
    {
      level_mask ^= (1UL << 0);
      (void)DiService_Update(level_mask, i);
    }
    expect_u32("fifo capped", DiService_PendingEvents(), DI_EVENT_CAPACITY);
    expect_u32("overflow counted", DiService_OverflowCount(), 2U);
    expect_u32("last sequence", DiService_LastSequence(), steps);
    /* Oldest retained event is seq (steps - CAPACITY + 1). */
    expect_bool("peek oldest", DiService_PeekEvent(0U, &ev), true);
    expect_u32("oldest seq", ev.sequence, steps - DI_EVENT_CAPACITY + 1U);
  }

  /* Fault marks invalid but keeps the last snapshot readable. */
  DiService_Init();
  DiService_ApplySnapshot(0x0000AAUL, 0U);
  DiService_SetInvalid();
  {
    uint32_t snap = 0xFFFFFFFFUL;
    expect_bool("invalid after fault", DiService_GetSnapshot(&snap), false);
    expect_u32("snapshot preserved", snap, 0x0000AAUL);
  }

  if (failures == 0)
  {
    printf("\nALL DI-SERVICE TESTS PASSED\n");
  }
  else
  {
    printf("\n%d TEST(S) FAILED\n", failures);
  }
  return failures;
}

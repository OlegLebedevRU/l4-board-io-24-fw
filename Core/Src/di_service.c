#include "di_service.h"
#include <stddef.h>

/*
 * DI service implementation (plan Этап 12 / PR8). Pure/HAL-free: all state is
 * module-static and every timestamp comes from the caller. See di_service.h for
 * the DI numbering contract (DI N <-> raw bit N-1).
 */

/* Current 24-bit input levels (bit i = DI (i+1)). */
static uint32_t di_state = 0U;

/* Cumulative changes since the last DiService_ClearChangedMask(). */
static uint32_t di_changed_mask = 0U;

/* Monotonic sequence number of the most recent event (0 = none yet). */
static uint32_t di_last_sequence = 0U;
static uint32_t di_last_change_ts = 0U;

/* Inputs are untrusted until the first snapshot is applied (or after a fault). */
static bool di_valid = false;
static bool di_populated = false;

/* Change-event FIFO (ring buffer). Oldest event is at di_tail. */
static DiEvent di_fifo[DI_EVENT_CAPACITY];
static uint32_t di_head = 0U;   /* next write slot                 */
static uint32_t di_tail = 0U;   /* oldest pending event slot       */
static uint32_t di_count = 0U;  /* number of pending events        */
static uint32_t di_overflow = 0U;

static void di_push_event(uint32_t changed_mask, uint32_t level_mask,
                          uint32_t timestamp_ms)
{
  DiEvent *ev;

  /* If the FIFO is full, drop the oldest event and count the overflow so the
   * loss is always observable; the snapshot itself stays correct. */
  if (di_count == DI_EVENT_CAPACITY)
  {
    di_tail = (di_tail + 1U) % DI_EVENT_CAPACITY;
    di_count--;
    di_overflow++;
  }

  ev = &di_fifo[di_head];
  ev->sequence = di_last_sequence;
  ev->timestamp_ms = timestamp_ms;
  ev->changed_mask = changed_mask;
  ev->level_mask = level_mask;

  di_head = (di_head + 1U) % DI_EVENT_CAPACITY;
  di_count++;
}

void DiService_Init(void)
{
  di_state = 0U;
  di_changed_mask = 0U;
  di_last_sequence = 0U;
  di_last_change_ts = 0U;
  di_valid = false;
  di_populated = false;

  di_head = 0U;
  di_tail = 0U;
  di_count = 0U;
  di_overflow = 0U;
}

void DiService_ApplySnapshot(uint32_t inputs_24, uint32_t timestamp_ms)
{
  di_state = inputs_24 & DI_INPUT_MASK;
  di_changed_mask = 0U;
  di_last_change_ts = timestamp_ms;
  di_valid = true;
  di_populated = true;
  /* A full snapshot deliberately does not emit per-input change events. */
}

uint32_t DiService_Update(uint32_t inputs_24, uint32_t timestamp_ms)
{
  uint32_t levels = inputs_24 & DI_INPUT_MASK;
  uint32_t changed;

  if (!di_valid)
  {
    return 0U;
  }

  changed = levels ^ di_state;
  if (changed == 0U)
  {
    return 0U;
  }

  di_state = levels;
  di_changed_mask |= changed;
  di_last_change_ts = timestamp_ms;
  di_last_sequence++;
  di_push_event(changed, levels, timestamp_ms);

  return changed;
}

void DiService_SetInvalid(void)
{
  di_valid = false;
}

bool DiService_IsValid(void)
{
  return di_valid;
}

bool DiService_GetSnapshot(uint32_t *inputs_24)
{
  if (inputs_24 != NULL)
  {
    *inputs_24 = di_populated ? di_state : 0U;
  }
  return di_valid;
}

bool DiService_GetChannel(uint8_t channel, bool *level)
{
  if ((level == NULL) ||
      (channel < DI_CHANNEL_MIN) || (channel > DI_CHANNEL_MAX))
  {
    return false;
  }
  *level = ((di_state >> (uint32_t)(channel - 1U)) & 1U) != 0U;
  return true;
}

uint32_t DiService_GetChangedMask(void)
{
  return di_changed_mask;
}

void DiService_ClearChangedMask(void)
{
  di_changed_mask = 0U;
}

uint32_t DiService_LastSequence(void)
{
  return di_last_sequence;
}

uint32_t DiService_LastChangeTimestamp(void)
{
  return di_last_change_ts;
}

uint32_t DiService_PendingEvents(void)
{
  return di_count;
}

bool DiService_PeekEvent(uint32_t index, DiEvent *out)
{
  uint32_t slot;

  if ((out == NULL) || (index >= di_count))
  {
    return false;
  }

  slot = (di_tail + index) % DI_EVENT_CAPACITY;
  *out = di_fifo[slot];
  return true;
}

uint32_t DiService_AckThrough(uint32_t ack_seq)
{
  uint32_t removed = 0U;

  while (di_count > 0U)
  {
    if (di_fifo[di_tail].sequence > ack_seq)
    {
      break;
    }
    di_tail = (di_tail + 1U) % DI_EVENT_CAPACITY;
    di_count--;
    removed++;
  }
  return removed;
}

uint32_t DiService_OverflowCount(void)
{
  return di_overflow;
}

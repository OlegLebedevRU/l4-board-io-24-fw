#ifndef DI_SERVICE_H
#define DI_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Digital-input service (plan Этап 12 / PR8).
 *
 * Turns raw 24-bit TIC10024-Q1 input snapshots into a stable application model:
 *   - current debounced state of the 24 inputs;
 *   - a monotonic sequence number and last-change timestamp;
 *   - a cumulative "changed since last clear" bitmap;
 *   - an overflow-counted FIFO of change events;
 *   - a validity/health flag (inputs are marked untrusted after a TIC fault).
 *
 * The module is intentionally HAL-free so it is the single source of truth for
 * DI numbering and can be unit tested on a host. Timestamps are supplied by the
 * caller (e.g. HAL_GetTick()); the module never reads hardware directly.
 *
 * DI numbering (documented contract):
 *   Public DI channel N (1..24) corresponds to raw input bit (N - 1).
 *   inputs_24 bit0 -> DI 1, bit23 -> DI 24. Bits 24..31 are ignored.
 */

#define DI_CHANNEL_COUNT     (24U)
#define DI_CHANNEL_MIN       (1U)
#define DI_CHANNEL_MAX       (24U)
#define DI_INPUT_MASK        (0x00FFFFFFUL)

/* Depth of the change-event FIFO. Each Update that changes >=1 input pushes one
 * event covering all simultaneous changes. */
#ifndef DI_EVENT_CAPACITY
#define DI_EVENT_CAPACITY    (16U)
#endif

typedef struct
{
  uint32_t sequence;      /* monotonic, starts at 1 for the first event      */
  uint32_t timestamp_ms;  /* caller-supplied timestamp of the change         */
  uint32_t changed_mask;  /* bits (0..23) that changed in this event         */
  uint32_t level_mask;    /* resulting 24-bit input levels after the change  */
} DiEvent;

/* Reset all state. Inputs start INVALID until the first snapshot is applied. */
void DiService_Init(void);

/*
 * Recovery path: install a full 24-bit snapshot WITHOUT generating change
 * events, and mark the inputs valid. Use this once after (re)configuring the
 * TIC and before resuming the event-based model. Clears the changed bitmap.
 */
void DiService_ApplySnapshot(uint32_t inputs_24, uint32_t timestamp_ms);

/*
 * Normal path: compare inputs_24 against the current state. If anything
 * changed, update the state, OR the delta into the changed bitmap, bump the
 * sequence number, and push one event (overflow-counted). Returns the 24-bit
 * changed mask (0 if nothing changed or inputs are invalid).
 */
uint32_t DiService_Update(uint32_t inputs_24, uint32_t timestamp_ms);

/* Mark inputs untrusted after a TIC read/verify failure. State is preserved but
 * DiService_IsValid() returns false until a new snapshot is applied. */
void DiService_SetInvalid(void);
bool DiService_IsValid(void);

/* Current snapshot. Returns validity; *inputs_24 is always written (0 if never
 * populated). Reading the snapshot never destroys the event journal. */
bool DiService_GetSnapshot(uint32_t *inputs_24);

/* Level of one DI channel (1..24). Returns false for out-of-range channels. */
bool DiService_GetChannel(uint8_t channel, bool *level);

/* Cumulative "changed since last clear" bitmap and its explicit reset. */
uint32_t DiService_GetChangedMask(void);
void     DiService_ClearChangedMask(void);

/* Last-change bookkeeping. */
uint32_t DiService_LastSequence(void);
uint32_t DiService_LastChangeTimestamp(void);

/* --- Event journal (explicit master acknowledgement) -------------------- */

/* Number of events currently held in the FIFO. */
uint32_t DiService_PendingEvents(void);

/* Non-destructive peek at pending event #index (0 = oldest). Returns false if
 * index is out of range or out points to NULL. */
bool DiService_PeekEvent(uint32_t index, DiEvent *out);

/* Explicitly acknowledge (drop) all pending events with sequence <= ack_seq.
 * Returns the number of events removed. Peeking/reading never auto-acks. */
uint32_t DiService_AckThrough(uint32_t ack_seq);

/* Count of events dropped because the FIFO was full (oldest overwritten). */
uint32_t DiService_OverflowCount(void);

#endif /* DI_SERVICE_H */

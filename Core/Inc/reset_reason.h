#ifndef RESET_REASON_H
#define RESET_REASON_H

#include <stdbool.h>
#include <stdint.h>

/* Bit flags describing why the MCU last reset. */
#define RESET_REASON_NONE        (0x00U)
#define RESET_REASON_LOW_POWER   (0x01U)  /* Illegal low-power / LPWR reset.   */
#define RESET_REASON_WWDG        (0x02U)  /* Window watchdog reset.            */
#define RESET_REASON_IWDG        (0x04U)  /* Independent watchdog reset.       */
#define RESET_REASON_SOFTWARE    (0x08U)  /* NVIC system reset request.        */
#define RESET_REASON_PIN         (0x10U)  /* External NRST pin reset.          */
#define RESET_REASON_BOR_POR     (0x20U)  /* Power-on / brown-out reset.       */
#define RESET_REASON_OPTION_BYTE (0x40U)  /* Option-byte loader reset.         */

/*
 * Latch and clear the RCC reset flags. Must be called once, early in startup,
 * before any subsystem that might rely on the reason. Idempotent per boot:
 * the second call returns the cached value because flags are already cleared.
 */
void ResetReason_Capture(void);

/* Bitmask of RESET_REASON_* captured at boot. */
uint8_t ResetReason_Get(void);

/* True if the last reset was caused by the independent watchdog. */
bool ResetReason_WasWatchdog(void);

#endif /* RESET_REASON_H */

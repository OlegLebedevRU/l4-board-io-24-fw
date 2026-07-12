#ifndef WATCHDOG_H
#define WATCHDOG_H

/*
 * Independent watchdog (IWDG) driver using direct register access so the
 * safety watchdog carries no dependency on the HAL IWDG module.
 *
 * Timeout budget: LSI ~32 kHz, prescaler /32 -> 1 kHz, reload 1000 -> ~1 s.
 * Once started, the IWDG cannot be stopped except by reset, and it keeps
 * running through SWD halt only if the debug freeze bit is not set.
 */

void Watchdog_Init(void);
void Watchdog_Refresh(void);

#endif /* WATCHDOG_H */

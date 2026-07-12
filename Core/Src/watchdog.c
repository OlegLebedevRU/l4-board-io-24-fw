#include "watchdog.h"
#include "main.h"

/* IWDG key register command values. */
#define IWDG_KEY_RELOAD             (0x0000AAAAU)
#define IWDG_KEY_ENABLE             (0x0000CCCCU)
#define IWDG_KEY_WRITE_ACCESS       (0x00005555U)

/* Prescaler code 3 -> divide LSI by 32 (see reference manual). */
#define IWDG_PRESCALER_DIV32        (0x03U)

/* Reload for ~1 s timeout at LSI/32 (~32 kHz / 32 = ~1 kHz). */
#define IWDG_RELOAD_1S              (1000U)

/* Bounded wait so a stalled status register can never hang startup forever. */
#define IWDG_STATUS_WAIT_MAX        (100000U)

void Watchdog_Init(void)
{
  uint32_t guard;

  /* Starting the IWDG also switches on the LSI clock in hardware. */
  IWDG->KR = IWDG_KEY_ENABLE;

  /* Unlock PR/RLR for writing. */
  IWDG->KR = IWDG_KEY_WRITE_ACCESS;
  IWDG->PR = IWDG_PRESCALER_DIV32;
  IWDG->RLR = IWDG_RELOAD_1S;

  /* Wait until the prescaler/reload updates have been applied. */
  guard = 0U;
  while ((IWDG->SR != 0U) && (guard < IWDG_STATUS_WAIT_MAX))
  {
    guard++;
  }

  /* Load the counter with the reload value. */
  IWDG->KR = IWDG_KEY_RELOAD;
}

void Watchdog_Refresh(void)
{
  IWDG->KR = IWDG_KEY_RELOAD;
}

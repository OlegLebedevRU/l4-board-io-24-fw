#include "reset_reason.h"
#include "main.h"

static uint8_t  reset_flags = RESET_REASON_NONE;
static bool     captured = false;

void ResetReason_Capture(void)
{
  uint32_t csr;

  if (captured)
  {
    return;
  }

  csr = RCC->CSR;

  reset_flags = RESET_REASON_NONE;

  if ((csr & RCC_CSR_LPWRRSTF) != 0U)
  {
    reset_flags |= RESET_REASON_LOW_POWER;
  }
  if ((csr & RCC_CSR_WWDGRSTF) != 0U)
  {
    reset_flags |= RESET_REASON_WWDG;
  }
  if ((csr & RCC_CSR_IWDGRSTF) != 0U)
  {
    reset_flags |= RESET_REASON_IWDG;
  }
  if ((csr & RCC_CSR_SFTRSTF) != 0U)
  {
    reset_flags |= RESET_REASON_SOFTWARE;
  }
  if ((csr & RCC_CSR_PINRSTF) != 0U)
  {
    reset_flags |= RESET_REASON_PIN;
  }
  if ((csr & RCC_CSR_PWRRSTF) != 0U)
  {
    reset_flags |= RESET_REASON_BOR_POR;
  }
  if ((csr & RCC_CSR_OBLRSTF) != 0U)
  {
    reset_flags |= RESET_REASON_OPTION_BYTE;
  }

  /* Clear all reset flags so the next boot reports only its own cause. */
  RCC->CSR |= RCC_CSR_RMVF;

  captured = true;
}

uint8_t ResetReason_Get(void)
{
  return reset_flags;
}

bool ResetReason_WasWatchdog(void)
{
  return (reset_flags & RESET_REASON_IWDG) != 0U;
}

#include "tic10x24.h"
#include "board_pins.h"
#include "main.h"

/*
 * TIC10024-Q1 driver — register-level protocol per docs/tic10024-spi-contract.md
 * (TI SCPS268A). SPI mode 1, 32-bit MSB-first frames, odd parity, read is
 * same-frame (SO returns the addressed register's data in the same transaction).
 *
 * All SPI traffic runs in the main context. The INT_N ISR only sets a flag.
 */

extern SPI_HandleTypeDef hspi1;

#define TIC_SPI_TIMEOUT_MS 5U
#define TIC_MAX_RETRIES    3U

/* INT_N event flag, written from EXTI ISR only. */
static volatile bool tic_event_pending = false;
static bool tic_configured = false;

/* ------------------------------------------------------------------------- */
/* Pure protocol primitives live in tic_frame.c (HAL-free, host-testable):    */
/*   Tic_OddParityBit, Tic_BuildFrame, Tic_CrcCcitt.                          */
/* ------------------------------------------------------------------------- */

static uint32_t tic_popcount(uint32_t v)
{
  uint32_t c = 0U;
  while (v)
  {
    v &= (v - 1U);
    c++;
  }
  return c;
}

/* ------------------------------------------------------------------------- */
/* Low-level SPI transaction.                                                 */
/* ------------------------------------------------------------------------- */

static TicStatus tic_xfer(uint32_t tx_frame, uint32_t *rx_frame)
{
  uint8_t tx[4];
  uint8_t rx[4] = {0};

  tx[0] = (uint8_t)(tx_frame >> 24);
  tx[1] = (uint8_t)(tx_frame >> 16);
  tx[2] = (uint8_t)(tx_frame >> 8);
  tx[3] = (uint8_t)(tx_frame);

  if (HAL_SPI_TransmitReceive(&hspi1, tx, rx, 4U, TIC_SPI_TIMEOUT_MS) != HAL_OK)
  {
    return TIC_TIMEOUT;
  }

  /* Force NSS high so the device latches the write and releases INT on the CS
   * rising edge (hardware NSS is driven low only while SPE is set). */
  __HAL_SPI_DISABLE(&hspi1);

  uint32_t frame = ((uint32_t)rx[0] << 24) | ((uint32_t)rx[1] << 16) |
                   ((uint32_t)rx[2] << 8) | (uint32_t)rx[3];

  /* SO uses odd parity over the full 32-bit word. */
  if ((tic_popcount(frame) & 1U) == 0U)
  {
    return TIC_PARITY_ERROR;
  }

  if (rx_frame != NULL)
  {
    *rx_frame = frame;
  }
  return TIC_OK;
}

/* ------------------------------------------------------------------------- */
/* Register access.                                                           */
/* ------------------------------------------------------------------------- */

TicStatus Tic_ReadRegister(TicRegister reg, uint32_t *data24)
{
  uint32_t rx = 0U;
  TicStatus st = TIC_ERROR;

  for (uint32_t attempt = 0U; attempt < TIC_MAX_RETRIES; attempt++)
  {
    st = tic_xfer(Tic_BuildFrame(false, (uint8_t)reg, 0U), &rx);
    if (st == TIC_OK)
    {
      break;
    }
  }
  if (st != TIC_OK)
  {
    return st;
  }

  if (data24 != NULL)
  {
    *data24 = (rx >> 1) & 0x00FFFFFFUL;   /* SO data is bits 24..1 */
  }
  return TIC_OK;
}

TicStatus Tic_WriteRegister(TicRegister reg, uint32_t data24)
{
  TicStatus st = TIC_ERROR;

  for (uint32_t attempt = 0U; attempt < TIC_MAX_RETRIES; attempt++)
  {
    st = tic_xfer(Tic_BuildFrame(true, (uint8_t)reg, data24), NULL);
    if (st == TIC_OK)
    {
      break;
    }
  }
  return st;
}

/* ------------------------------------------------------------------------- */
/* Event capture (INT_N).                                                     */
/* ------------------------------------------------------------------------- */

void Tic_Init(void)
{
  tic_event_pending = false;
  tic_configured = false;
}

bool Tic_HasEvent(void)
{
  return tic_event_pending;
}

void Tic_ClearEvent(void)
{
  tic_event_pending = false;
}

bool Tic_IsConfigured(void)
{
  return tic_configured;
}

/*
 * INT_N is active-low; the production EXTI edge is FALLING. Both callbacks are
 * kept so the flag is captured regardless of the configured edge. The ISR does
 * no SPI traffic (contract requirement).
 */
void HAL_GPIO_EXTI_Rising_Callback(uint16_t GPIO_Pin)
{
  if (GPIO_Pin == TIC_INT_N_Pin)
  {
    tic_event_pending = true;
  }
}

void HAL_GPIO_EXTI_Falling_Callback(uint16_t GPIO_Pin)
{
  if (GPIO_Pin == TIC_INT_N_Pin)
  {
    tic_event_pending = true;
  }
}

/* ------------------------------------------------------------------------- */
/* Bring-up / configuration.                                                  */
/* ------------------------------------------------------------------------- */

TicStatus Tic_Configure(void)
{
  uint32_t val = 0U;

  tic_configured = false;

  /* Ensure the device is awake. EN/WAKE assumed active-high; verify on HW. */
  HAL_GPIO_WritePin(TIC_EN_WAKE_GPIO_Port, TIC_EN_WAKE_Pin, GPIO_PIN_SET);
  HAL_Delay(1U);   /* >> tINITIATION (45 us) */

  /* 1) Identify the device. */
  if (Tic_ReadRegister(TIC_REG_DEVICE_ID, &val) != TIC_OK)
  {
    return TIC_ERROR;
  }
  if (((val >> TIC_DEVICE_ID_MAJOR_SHIFT) & TIC_DEVICE_ID_MAJOR_MASK) !=
      TIC_DEVICE_ID_MAJOR_VALUE)
  {
    return TIC_ERROR;
  }

  /* 2) Software reset, then clear POR via an INT_STAT read. */
  (void)Tic_WriteRegister(TIC_REG_CONFIG, TIC_CONFIG_RESET);
  HAL_Delay(1U);
  (void)Tic_ReadRegister(TIC_REG_INT_STAT, &val);

  /* 3) Enable all 24 inputs (device idle: TRIGGER=0 after reset). */
  if (Tic_WriteRegister(TIC_REG_IN_EN, TIC_IN_EN_ALL) != TIC_OK)
  {
    return TIC_ERROR;
  }

  /* 4) Continuous mode (POLL_EN=0), static INT (INT_CONFIG=0), start (TRIGGER=1). */
  if (Tic_WriteRegister(TIC_REG_CONFIG, TIC_CONFIG_TRIGGER) != TIC_OK)
  {
    return TIC_ERROR;
  }
  HAL_Delay(1U);   /* > tSTARTUP (200..400 us) */

  /* 5) Verify configuration read-back. */
  if (Tic_VerifyConfiguration() != TIC_OK)
  {
    return TIC_ERROR;
  }

  /* Clear any startup INT (first detect cycle sets SSC). */
  (void)Tic_ReadRegister(TIC_REG_INT_STAT, &val);
  tic_event_pending = false;

  tic_configured = true;
  return TIC_OK;
}

TicStatus Tic_VerifyConfiguration(void)
{
  uint32_t in_en = 0U;
  uint32_t config = 0U;

  if (Tic_ReadRegister(TIC_REG_IN_EN, &in_en) != TIC_OK)
  {
    return TIC_ERROR;
  }
  if ((in_en & 0x00FFFFFFUL) != TIC_IN_EN_ALL)
  {
    return TIC_ERROR;
  }

  if (Tic_ReadRegister(TIC_REG_CONFIG, &config) != TIC_OK)
  {
    return TIC_ERROR;
  }
  /* TRIGGER must be set; POLL_EN must be clear (continuous mode). */
  if (((config & TIC_CONFIG_TRIGGER) == 0U) ||
      ((config & TIC_CONFIG_POLL_EN) != 0U))
  {
    return TIC_ERROR;
  }
  return TIC_OK;
}

/* ------------------------------------------------------------------------- */
/* High-level reads.                                                          */
/* ------------------------------------------------------------------------- */

TicStatus Tic_ReadInputs(uint32_t *inputs_24)
{
  uint32_t val = 0U;
  TicStatus st;

  if (!tic_configured)
  {
    if (inputs_24 != NULL)
    {
      *inputs_24 = 0U;
    }
    return TIC_NOT_CONFIGURED;
  }

  st = Tic_ReadRegister(TIC_REG_IN_STAT_COMP, &val);
  if (inputs_24 != NULL)
  {
    *inputs_24 = (st == TIC_OK) ? (val & 0x00FFFFFFUL) : 0U;
  }
  return st;
}

TicStatus Tic_ReadInterruptStatus(uint32_t *status)
{
  uint32_t val = 0U;
  TicStatus st;

  if (!tic_configured)
  {
    if (status != NULL)
    {
      *status = 0U;
    }
    return TIC_NOT_CONFIGURED;
  }

  /* A READ of INT_STAT clears it and releases INT_N on the CS rising edge. */
  st = Tic_ReadRegister(TIC_REG_INT_STAT, &val);
  if (st == TIC_OK)
  {
    tic_event_pending = false;
  }
  if (status != NULL)
  {
    *status = (st == TIC_OK) ? (val & 0x00FFFFFFUL) : 0U;
  }
  return st;
}

TicStatus Tic_ClearInterruptStatus(void)
{
  return Tic_ReadInterruptStatus(NULL);
}

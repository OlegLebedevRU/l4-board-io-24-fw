#ifndef RS485_TRANSPORT_H
#define RS485_TRANSPORT_H

#include <stdbool.h>
#include <stdint.h>

#include "rs485_frame.h"
#include "stm32g0xx_hal.h"

#define RS485_BAUD_RATE                 (115200U)
#define RS485_CHARACTER_BITS_8N1         (10U)
/* Modbus RTU T3.5 silence interval after the last received character. */
#define RS485_RTO_FRAME_END_BITS         (35U)

typedef struct
{
  uint32_t crc_errors;
  uint32_t framing_errors;
  uint32_t overrun_errors;
  uint32_t timeout_errors;
  uint32_t rx_overflow_errors;
  uint32_t tx_errors;
} Rs485TransportCounters;

typedef enum
{
  RS485_TRANSPORT_OK = 0,
  RS485_TRANSPORT_BUSY,
  RS485_TRANSPORT_BAD_ARGUMENT,
  RS485_TRANSPORT_TOO_LONG,
  RS485_TRANSPORT_HAL_ERROR
} Rs485TransportResult;

/* Call once after USART1 is configured for hardware DE RS-485 operation. */
Rs485TransportResult Rs485Transport_Init(UART_HandleTypeDef *huart);
bool Rs485Transport_IsReady(void);

/*
 * Receives one complete Modbus-RTU-sized frame, if available. The frame is
 * copied into caller storage and consumed only when the supplied buffer fits.
 */
bool Rs485Transport_ReceiveFrame(uint8_t *data, uint16_t capacity, uint16_t *length);
void Rs485Transport_DiscardFrame(void);

/* Non-blocking transmit. Data is copied internally; hardware USART_DE owns PB3. */
Rs485TransportResult Rs485Transport_Send(const uint8_t *data, uint16_t length);
bool Rs485Transport_IsTxBusy(void);

/* Called by the protocol layer after it rejects a complete frame CRC. */
void Rs485Transport_ReportCrcError(void);
Rs485TransportCounters Rs485Transport_GetCounters(void);

/* HAL callback entry points: short ISR-only work; no frame parsing here. */
void Rs485Transport_OnRxCompleteISR(UART_HandleTypeDef *huart);
void Rs485Transport_OnTxCompleteISR(UART_HandleTypeDef *huart);
void Rs485Transport_OnErrorISR(UART_HandleTypeDef *huart);

#endif /* RS485_TRANSPORT_H */

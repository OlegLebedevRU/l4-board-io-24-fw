#include "rs485_transport.h"

#include "rs485_frame.h"

#include <string.h>

static UART_HandleTypeDef *rs485_uart;
static Rs485FrameAssembler rs485_rx_frame;
static uint8_t rs485_rx_byte;
static uint8_t rs485_tx_buffer[RS485_MAX_FRAME_LENGTH];
static volatile bool rs485_initialized;
static volatile bool rs485_rx_armed;
static volatile bool rs485_tx_busy;
static volatile Rs485TransportCounters rs485_counters;

static bool Rs485Transport_ArmReceive(void)
{
  if (!rs485_initialized || rs485_rx_armed || rs485_rx_frame.complete)
  {
    return true;
  }

  if (HAL_UART_Receive_IT(rs485_uart, &rs485_rx_byte, 1U) != HAL_OK)
  {
    return false;
  }

  rs485_rx_armed = true;
  return true;
}

static void Rs485Transport_ClearReceiverTimeout(void)
{
  __HAL_UART_CLEAR_FLAG(rs485_uart, UART_CLEAR_RTOF);
  SET_BIT(rs485_uart->Instance->CR2, USART_CR2_RTOEN);
}

Rs485TransportResult Rs485Transport_Init(UART_HandleTypeDef *huart)
{
  if ((huart == NULL) || (huart->Instance != USART1))
  {
    return RS485_TRANSPORT_BAD_ARGUMENT;
  }

  rs485_uart = huart;
  Rs485Frame_Init(&rs485_rx_frame);
  (void)memset((void *)&rs485_counters, 0, sizeof(rs485_counters));
  rs485_rx_armed = false;
  rs485_tx_busy = false;
  rs485_initialized = true;

  /* 8N1 uses ten bits per character. This produces a T3.5 frame boundary. */
  MODIFY_REG(rs485_uart->Instance->RTOR, USART_RTOR_RTO,
             RS485_RTO_FRAME_END_BITS);
  Rs485Transport_ClearReceiverTimeout();
  __HAL_UART_ENABLE_IT(rs485_uart, UART_IT_RTO);

  if (!Rs485Transport_ArmReceive())
  {
    rs485_initialized = false;
    return RS485_TRANSPORT_HAL_ERROR;
  }

  return RS485_TRANSPORT_OK;
}

bool Rs485Transport_IsReady(void)
{
  return rs485_initialized;
}

bool Rs485Transport_ReceiveFrame(uint8_t *data, uint16_t capacity, uint16_t *length)
{
  bool received;

  if (!rs485_initialized)
  {
    return false;
  }

  received = Rs485Frame_CopyComplete(&rs485_rx_frame, data, capacity, length);
  if (received)
  {
    Rs485Frame_Consume(&rs485_rx_frame);
    if (!Rs485Transport_ArmReceive())
    {
      rs485_counters.overrun_errors++;
    }
  }

  return received;
}

void Rs485Transport_DiscardFrame(void)
{
  if (!rs485_initialized || !rs485_rx_frame.complete)
  {
    return;
  }

  Rs485Frame_Consume(&rs485_rx_frame);
  if (!Rs485Transport_ArmReceive())
  {
    rs485_counters.overrun_errors++;
  }
}

Rs485TransportResult Rs485Transport_Send(const uint8_t *data, uint16_t length)
{
  if (!rs485_initialized || (data == NULL) || (length == 0U))
  {
    return RS485_TRANSPORT_BAD_ARGUMENT;
  }
  if (length > RS485_MAX_FRAME_LENGTH)
  {
    return RS485_TRANSPORT_TOO_LONG;
  }
  if (rs485_tx_busy)
  {
    return RS485_TRANSPORT_BUSY;
  }

  (void)memcpy(rs485_tx_buffer, data, length);
  rs485_tx_busy = true;
  if (HAL_UART_Transmit_IT(rs485_uart, rs485_tx_buffer, length) != HAL_OK)
  {
    rs485_tx_busy = false;
    rs485_counters.tx_errors++;
    return RS485_TRANSPORT_HAL_ERROR;
  }

  /* USART1 hardware automatically asserts/releases PB3 (DE) around the frame. */
  return RS485_TRANSPORT_OK;
}

bool Rs485Transport_IsTxBusy(void)
{
  return rs485_tx_busy;
}

void Rs485Transport_ReportCrcError(void)
{
  rs485_counters.crc_errors++;
}

Rs485TransportCounters Rs485Transport_GetCounters(void)
{
  Rs485TransportCounters counters;
  counters.crc_errors = rs485_counters.crc_errors;
  counters.framing_errors = rs485_counters.framing_errors;
  counters.overrun_errors = rs485_counters.overrun_errors;
  counters.timeout_errors = rs485_counters.timeout_errors;
  counters.rx_overflow_errors = rs485_counters.rx_overflow_errors;
  counters.tx_errors = rs485_counters.tx_errors;
  return counters;
}

void Rs485Transport_OnRxCompleteISR(UART_HandleTypeDef *huart)
{
  if (!rs485_initialized || (huart != rs485_uart))
  {
    return;
  }

  rs485_rx_armed = false;
  if (!Rs485Frame_Append(&rs485_rx_frame, rs485_rx_byte))
  {
    rs485_counters.rx_overflow_errors++;
  }

  if (!Rs485Transport_ArmReceive())
  {
    rs485_counters.overrun_errors++;
  }
}

void Rs485Transport_OnTxCompleteISR(UART_HandleTypeDef *huart)
{
  if (rs485_initialized && (huart == rs485_uart))
  {
    /* HAL invokes this only after TC; USART hardware has released DE safely. */
    rs485_tx_busy = false;
  }
}

void Rs485Transport_OnErrorISR(UART_HandleTypeDef *huart)
{
  uint32_t errors;

  if (!rs485_initialized || (huart != rs485_uart))
  {
    return;
  }

  errors = huart->ErrorCode;
  rs485_rx_armed = false;

  if ((errors & HAL_UART_ERROR_FE) != 0U)
  {
    rs485_counters.framing_errors++;
  }
  if ((errors & HAL_UART_ERROR_ORE) != 0U)
  {
    rs485_counters.overrun_errors++;
  }
  if ((errors & HAL_UART_ERROR_RTO) != 0U)
  {
    /* RTO is the normal 3.5-character end-of-frame delimiter, not an error. */
    Rs485Frame_EndGap(&rs485_rx_frame);
  }

  huart->ErrorCode = HAL_UART_ERROR_NONE;
  Rs485Transport_ClearReceiverTimeout();
  if (!rs485_rx_frame.complete && !Rs485Transport_ArmReceive())
  {
    rs485_counters.overrun_errors++;
  }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
  Rs485Transport_OnRxCompleteISR(huart);
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
  Rs485Transport_OnTxCompleteISR(huart);
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  Rs485Transport_OnErrorISR(huart);
}

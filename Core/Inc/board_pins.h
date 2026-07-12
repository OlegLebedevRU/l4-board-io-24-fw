#ifndef BOARD_PINS_H
#define BOARD_PINS_H

#include "main.h"

#define EN_LO_Pin                   EN_74HC4514__1_Pin
#define EN_LO_GPIO_Port             EN_74HC4514__1_GPIO_Port
#define EN_HI_Pin                   EN_74HC4514__2_Pin
#define EN_HI_GPIO_Port             EN_74HC4514__2_GPIO_Port
#define MASTER_SW_EN_Pin            TPS1H100_IN___MASTER_SW_EN_Pin
#define MASTER_SW_EN_GPIO_Port      TPS1H100_IN___MASTER_SW_EN_GPIO_Port
#define DIAG_EN_Pin                 TPS1H100_DIAG_EN_Pin
#define DIAG_EN_GPIO_Port           TPS1H100_DIAG_EN_GPIO_Port

#define DECODER_A0_Pin              A0_74HC4514_Pin
#define DECODER_A0_GPIO_Port        A0_74HC4514_GPIO_Port
#define DECODER_A1_Pin              A1_74HC4514_Pin
#define DECODER_A1_GPIO_Port        A1_74HC4514_GPIO_Port
#define DECODER_A2_Pin              A2_74HC4514_Pin
#define DECODER_A2_GPIO_Port        A2_74HC4514_GPIO_Port
#define DECODER_A3_Pin              A3_74HC4514_Pin
#define DECODER_A3_GPIO_Port        A3_74HC4514_GPIO_Port

/* TIC10024/TIC12400 digital-input monitor. */
#define TIC_CS_Pin                  GPIO_PIN_4          /* PA4, SPI1 NSS */
#define TIC_CS_GPIO_Port            GPIOA
#define TIC_EN_WAKE_Pin             TIC12400_EN_WAKE_Pin
#define TIC_EN_WAKE_GPIO_Port       TIC12400_EN_WAKE_GPIO_Port
#define TIC_INT_N_Pin               TIC12400_INT_N_Pin  /* PA11, EXTI11, active-low */
#define TIC_INT_N_GPIO_Port         TIC12400_INT_N_GPIO_Port

/* Local service / test input, active-low with pull-up (PC6). */
#define TEST_N_BOARD_Pin            TEST_N_Pin
#define TEST_N_BOARD_GPIO_Port      TEST_N_GPIO_Port

/* DIP address selector inputs (node address). */
#define DIP_ADDR0_BOARD_Pin         DIP_ADDR0_Pin
#define DIP_ADDR0_BOARD_GPIO_Port   DIP_ADDR0_GPIO_Port
#define DIP_ADDR1_BOARD_Pin         DIP_ADDR1_Pin
#define DIP_ADDR1_BOARD_GPIO_Port   DIP_ADDR1_GPIO_Port
#define DIP_ADDR2_BOARD_Pin         DIP_ADDR2_Pin
#define DIP_ADDR2_BOARD_GPIO_Port   DIP_ADDR2_GPIO_Port
#define DIP_ADDR3_BOARD_Pin         DIP_ADDR3_Pin
#define DIP_ADDR3_BOARD_GPIO_Port   DIP_ADDR3_GPIO_Port

/*
 * RS485_DE (PB3) is driven by the USART1 hardware DE line via HAL_RS485Ex.
 * It is intentionally NOT exposed as a board GPIO alias: application code must
 * not toggle it directly. DE is held low (idle) by the peripheral.
 */

#endif /* BOARD_PINS_H */

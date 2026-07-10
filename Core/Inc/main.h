/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32g0xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define LED_ERROR_Pin GPIO_PIN_9
#define LED_ERROR_GPIO_Port GPIOB
#define DIP_ADDR2_Pin GPIO_PIN_14
#define DIP_ADDR2_GPIO_Port GPIOC
#define DIP_ADDR3_Pin GPIO_PIN_15
#define DIP_ADDR3_GPIO_Port GPIOC
#define A0_74HC4514_Pin GPIO_PIN_0
#define A0_74HC4514_GPIO_Port GPIOA
#define A1_74HC4514_Pin GPIO_PIN_1
#define A1_74HC4514_GPIO_Port GPIOA
#define DIP_ADDR0_Pin GPIO_PIN_2
#define DIP_ADDR0_GPIO_Port GPIOA
#define DIP_ADDR1_Pin GPIO_PIN_3
#define DIP_ADDR1_GPIO_Port GPIOA
#define A2_74HC4514_Pin GPIO_PIN_0
#define A2_74HC4514_GPIO_Port GPIOB
#define A3_74HC4514_Pin GPIO_PIN_1
#define A3_74HC4514_GPIO_Port GPIOB
#define TIC12400_EN_WAKE_Pin GPIO_PIN_8
#define TIC12400_EN_WAKE_GPIO_Port GPIOA
#define TEST_N_Pin GPIO_PIN_6
#define TEST_N_GPIO_Port GPIOC
#define TIC12400_INT_N_Pin GPIO_PIN_11
#define TIC12400_INT_N_GPIO_Port GPIOA
#define TIC12400_INT_N_EXTI_IRQn EXTI4_15_IRQn
#define EN_74HC4514__1_Pin GPIO_PIN_12
#define EN_74HC4514__1_GPIO_Port GPIOA
#define TPS1H100_DIAG_EN_Pin GPIO_PIN_15
#define TPS1H100_DIAG_EN_GPIO_Port GPIOA
#define EN_74HC4514__2_Pin GPIO_PIN_4
#define EN_74HC4514__2_GPIO_Port GPIOB
#define TPS1H100_IN___MASTER_SW_EN_Pin GPIO_PIN_5
#define TPS1H100_IN___MASTER_SW_EN_GPIO_Port GPIOB
#define SPARE_Pin GPIO_PIN_6
#define SPARE_GPIO_Port GPIOB
#define SPAREB7_Pin GPIO_PIN_7
#define SPAREB7_GPIO_Port GPIOB
#define LED_STATUS_Pin GPIO_PIN_8
#define LED_STATUS_GPIO_Port GPIOB

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */

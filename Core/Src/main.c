/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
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
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "app_config.h"
#include "board_led.h"
#include "channel_diagnostics.h"
#include "channel_output.h"
#include "config_store.h"
#include "current_sense.h"
#include "di_service.h"
#include "dip_address.h"
#include "local_test.h"
#include "reset_reason.h"
#include "modbus_device.h"
#include "rs485_transport.h"
#include "test_button.h"
#include "tic10x24.h"
#include "watchdog.h"

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
ADC_HandleTypeDef hadc1;

SPI_HandleTypeDef hspi1;

UART_HandleTypeDef huart1;
/* USER CODE BEGIN PV */
TIM_HandleTypeDef htim16;
static uint32_t g_last_di_poll_ms = 0U;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_ADC1_Init(void);
static void MX_SPI1_Init(void);
static void MX_USART1_UART_Init(void);

/* USER CODE BEGIN PFP */
static void MX_TIM16_Init(void);
static void ServiceDigitalInputs(bool clear_interrupt_status);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

static void ServiceDigitalInputs(bool clear_interrupt_status)
{
  uint32_t tic_inputs = 0U;

  if (!Tic_IsConfigured())
  {
    return;
  }

  if (clear_interrupt_status)
  {
    uint32_t tic_status = 0U;
    (void)Tic_ReadInterruptStatus(&tic_status);
  }

  if (Tic_ReadInputs(&tic_inputs) == TIC_OK)
  {
    uint32_t now = HAL_GetTick();
    if (DiService_IsValid())
    {
      (void)DiService_Update(tic_inputs, now);
    }
    else
    {
      /* Recovered after a fault: re-baseline before resuming events. */
      DiService_ApplySnapshot(tic_inputs, now);
    }
  }
  else
  {
    DiService_SetInvalid();
  }

  if (clear_interrupt_status)
  {
    Tic_ClearEvent();
  }
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */
  ResetReason_Capture();
  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_ADC1_Init();
  MX_SPI1_Init();
  MX_USART1_UART_Init();
  /* USER CODE BEGIN 2 */
  MX_TIM16_Init();
  /* ADC calibration only; does not touch DIAG_EN or any power GPIO
   * (plan Этап 15 / PR11). Safe to run before the safe-state is latched. */
  CurrentSense_Init();
  Outputs_InitSafe();
  BoardLeds_Init();
  BoardLeds_StartupBlink();
  TestButton_Init();

  /* Latch the node address once, after safe-state, before the runtime loop. */
  DipAddress_Init();

  /* DIP=0000 is a local-only service mode: UART/RS-485 is deliberately not
   * attached to the protocol transport. Values 1..15 are Modbus RTU addresses
   * exactly as selected, without the former +1 offset. */
  if (DipAddress_GetRaw() != 0U)
  {
    if (Rs485Transport_Init(&huart1) != RS485_TRANSPORT_OK)
    {
      LedError_Set(true);
    }
  }

  /*
   * Load the versioned configuration record (plan Этап 17 / PR13). Runs
   * synchronously before ModbusDevice_Init() (which seeds its default/max
   * pulse registers from it) and before the runtime loop, so no channel
   * pulse can ever start before configuration validation has completed.
   * Falls back to compile-time safe defaults on any corruption/erased flash.
   */
  Config_Init();

  /* Minimal Modbus RTU slave bound to this node's DIP address (PR10). The
   * parser only forwards validated requests to the channel service; it never
   * drives power GPIO directly. */
  ModbusDevice_Init(DipAddress_GetNodeAddress());

  /* Initialise the TIC input-monitor event capture (INT_N), then bring the
   * device up per the datasheet contract. A configuration failure (device not
   * present / no answer) is surfaced on the error LED but must not block the
   * safety-critical power path, so we continue into the runtime loop. */
  Tic_Init();
  if (Tic_Configure() != TIC_OK)
  {
    LedError_Set(true);
  }

  /* Build the debounced DI model on top of the TIC. Take one full snapshot so
   * the event-based model starts from a known-good baseline; if the device is
   * not configured the inputs stay marked untrusted until recovery. */
  DiService_Init();
  if (Tic_IsConfigured())
  {
    uint32_t tic_inputs = 0U;
    if (Tic_ReadInputs(&tic_inputs) == TIC_OK)
    {
      DiService_ApplySnapshot(tic_inputs, HAL_GetTick());
      g_last_di_poll_ms = HAL_GetTick();
    }
    else
    {
      DiService_SetInvalid();
    }
  }

  /* A watchdog reset means the previous run hung: make it observable and
   * ensure we resume only from the safe state (never resume a pulse). */
  if (ResetReason_WasWatchdog())
  {
    LedError_Set(true);
  }

  /* Channel power-line diagnostics (PR12): a pure add-on state machine that
   * only ever issues short Channel_Start() pulses through the existing
   * safety-checked service; nothing above depends on it being ready earlier. */
  Diagnostics_Init();
  LocalTest_Init();

  /* Start the independent watchdog only after safe-state is established. */
  Watchdog_Init();

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    TestButton_Task();
    DipAddress_Task();
    if (DipAddress_ResetRequired())
    {
      /* Do not adopt a new identity live. Stop any current pulse through the
       * normal safe flyback sequence and prevent every queued follow-up. */
      Channel_Abort();
      Diagnostics_Cancel();
      LocalTest_Cancel();
    }
    Channel_Task();

    /* Non-blocking diagnostic pulse/sweep/calibration sequencing (PR12).
     * Only ever drives the channel service through Channel_Start(); never
     * touches power GPIO directly. */
    Diagnostics_Task();

    /* Local functional test scheduling is separate from diagnostics: it uses
     * normal LOCK_PULSE_MS opening pulses for channels 1..24. */
    LocalTest_Task();

    /* Dispatch one complete RS-485 frame as Modbus RTU (PR10). Requests are
     * validated and forwarded to the channel service; a malformed or wrongly
     * addressed frame cannot change any power output. */
    if ((DipAddress_GetRaw() != 0U) && !DipAddress_ResetRequired())
    {
      ModbusDevice_Poll();
    }

    /*
     * Keep the DI model live in the main context (never in the ISR). INT_N
     * events still get immediate service and INT_STAT clearing; a bounded
     * fallback poll also refreshes the snapshot if an EXTI edge is missed or
     * INT_N was already asserted before the NVIC saw a falling edge. The DI
     * service owns the debounced state, change bitmap and event journal (PR8).
     * TIC errors mark inputs untrusted but must not stall the power path.
     */
    if (Tic_IsConfigured())
    {
      uint32_t now = HAL_GetTick();
      bool event_pending = Tic_HasEvent();
      bool int_asserted =
          (HAL_GPIO_ReadPin(TIC12400_INT_N_GPIO_Port, TIC12400_INT_N_Pin) == GPIO_PIN_RESET);
      bool poll_due =
          ((uint32_t)(now - g_last_di_poll_ms) >= DI_POLL_INTERVAL_MS);

      if (event_pending || int_asserted || poll_due)
      {
        ServiceDigitalInputs(event_pending || int_asserted);
        g_last_di_poll_ms = now;
      }
    }

    if (TestButton_GetPressedEvent())
    {
      if (!DipAddress_ResetRequired())
      {
        if (DipAddress_GetRaw() == 0U)
        {
          (void)LocalTest_Start();
        }
        else
        {
          /* In Modbus mode TEST never opens a lock: it starts one short,
           * sequential diagnostic sweep of all channels. */
          (void)Diagnostics_StartSweep(0U);
        }
      }
    }

    {
      ChannelState channel_state = Channel_GetState();
      bool pulse_active = (channel_state == CHANNEL_STATE_PULSE_ACTIVE);
      bool spi_error = !Tic_IsConfigured() || !DiService_IsValid();
      bool transport_error = (DipAddress_GetRaw() != 0U) &&
                             !Rs485Transport_IsReady();
      bool error_active = spi_error || Channel_HasFault() ||
                          ResetReason_WasWatchdog() || transport_error;

      BoardLeds_Task(pulse_active, error_active,
                     CurrentSense_HasShortCircuit(),
                     DipAddress_ResetRequired());
    }


    /*
     * Health-gated watchdog service. The IWDG is refreshed only while the
     * power path stays consistent: a latched fault is acceptable as long as
     * the outputs are actually safe. If an emergency-off failed to reach
     * safe state, stop refreshing and let the watchdog reset the MCU.
     */
    bool healthy = true;
    if ((Channel_GetState() == CHANNEL_STATE_FAULT) && !Outputs_IsSafe())
    {
      healthy = false;
    }
    if (healthy)
    {
      Watchdog_Refresh();
    }

    HAL_Delay(1U);
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSIDiv = RCC_HSI_DIV1;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_NONE;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief ADC1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_ADC1_Init(void)
{

  /* USER CODE BEGIN ADC1_Init 0 */

  /* USER CODE END ADC1_Init 0 */

  ADC_ChannelConfTypeDef sConfig = {0};

  /* USER CODE BEGIN ADC1_Init 1 */

  /* USER CODE END ADC1_Init 1 */

  /** Configure the global features of the ADC (Clock, Resolution, Data Alignment and number of conversion)
  */
  hadc1.Instance = ADC1;
  hadc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV2;
  hadc1.Init.Resolution = ADC_RESOLUTION_12B;
  hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
  hadc1.Init.ScanConvMode = ADC_SCAN_DISABLE;
  hadc1.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
  hadc1.Init.LowPowerAutoWait = DISABLE;
  hadc1.Init.LowPowerAutoPowerOff = DISABLE;
  hadc1.Init.ContinuousConvMode = DISABLE;
  hadc1.Init.NbrOfConversion = 1;
  hadc1.Init.DiscontinuousConvMode = DISABLE;
  hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
  hadc1.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
  hadc1.Init.DMAContinuousRequests = DISABLE;
  hadc1.Init.Overrun = ADC_OVR_DATA_PRESERVED;
  /*
   * SamplingTimeCommon1/2: raised from the CubeMX default of 1.5 ADC cycles
   * to 160.5 cycles. TPS1H100 CS/SNS is a high-impedance node; 1.5 cycles is
   * far too short for the ADC sample-and-hold capacitor to settle and was
   * measured to under-report real load current by roughly an order of
   * magnitude (HIL test: ~57 mA reported vs ~1.5-2 A on a bench supply
   * meter for the same lock-solenoid pulse). NOTE: the .ioc does not
   * currently override this parameter (CubeMX default), so regenerating
   * code from the .ioc will silently revert this line; if the .ioc is ever
   * touched for ADC1, re-apply ADC_SAMPLETIME_160CYCLES_5 here or add the
   * override to the .ioc itself.
   */
  hadc1.Init.SamplingTimeCommon1 = ADC_SAMPLETIME_160CYCLES_5;
  hadc1.Init.SamplingTimeCommon2 = ADC_SAMPLETIME_160CYCLES_5;
  hadc1.Init.OversamplingMode = DISABLE;
  hadc1.Init.TriggerFrequencyMode = ADC_TRIGGER_FREQ_HIGH;
  if (HAL_ADC_Init(&hadc1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Regular Channel
  */
  sConfig.Channel = ADC_CHANNEL_10;
  sConfig.Rank = ADC_REGULAR_RANK_1;
  sConfig.SamplingTime = ADC_SAMPLINGTIME_COMMON_1;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN ADC1_Init 2 */

  /* USER CODE END ADC1_Init 2 */

}

/**
  * @brief SPI1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI1_Init(void)
{

  /* USER CODE BEGIN SPI1_Init 0 */

  /* USER CODE END SPI1_Init 0 */

  /* USER CODE BEGIN SPI1_Init 1 */

  /* USER CODE END SPI1_Init 1 */
  /* SPI1 parameter configuration*/
  /*
   * TIC10024-Q1 contract (docs/tic10024-spi-contract.md):
   *   - SPI mode 1: CPOL=0 (idle low), CPHA=1 (2EDGE). SI is latched on the
   *     falling SCLK edge and SO is valid on the falling edge.
   *   - 8-bit data size: 32-bit frames are sent as 4 contiguous bytes in one
   *     CS-low burst. The bring-up SPI_DATASIZE_4BIT was a placeholder and is
   *     replaced here per the datasheet.
   *   - Hardware NSS hard-output with NSS pulse DISABLED so CS stays low for the
   *     whole 32-bit transaction; the driver forces CS high between frames.
   *   - Prescaler /8 -> 2 MHz at 16 MHz PCLK, below the 4 MHz device maximum.
   */
  hspi1.Instance = SPI1;
  hspi1.Init.Mode = SPI_MODE_MASTER;
  hspi1.Init.Direction = SPI_DIRECTION_2LINES;
  hspi1.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi1.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi1.Init.CLKPhase = SPI_PHASE_2EDGE;
  hspi1.Init.NSS = SPI_NSS_HARD_OUTPUT;
  hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_8;
  hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi1.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi1.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi1.Init.CRCPolynomial = 7;
  hspi1.Init.CRCLength = SPI_CRC_LENGTH_DATASIZE;
  hspi1.Init.NSSPMode = SPI_NSS_PULSE_DISABLE;
  if (HAL_SPI_Init(&hspi1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN SPI1_Init 2 */

  /* USER CODE END SPI1_Init 2 */

}

/**
  * @brief USART1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART1_UART_Init(void)
{

  /* USER CODE BEGIN USART1_Init 0 */

  /* USER CODE END USART1_Init 0 */

  /* USER CODE BEGIN USART1_Init 1 */

  /* USER CODE END USART1_Init 1 */
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 115200;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  huart1.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
  huart1.Init.ClockPrescaler = UART_PRESCALER_DIV1;
  huart1.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
  if (HAL_RS485Ex_Init(&huart1, UART_DE_POLARITY_HIGH, 0, 0) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_SetTxFifoThreshold(&huart1, UART_TXFIFO_THRESHOLD_1_8) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_SetRxFifoThreshold(&huart1, UART_RXFIFO_THRESHOLD_1_8) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_DisableFifoMode(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */

  /* USER CODE END USART1_Init 2 */

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOB, LED_ERROR_Pin|A2_74HC4514_Pin|A3_74HC4514_Pin
                          |TPS1H100_IN___MASTER_SW_EN_Pin|LED_STATUS_Pin, GPIO_PIN_RESET);

  /* Active-low decoder enables must be high before their pins become outputs. */
  HAL_GPIO_WritePin(GPIOB, EN_74HC4514__2_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOA, A0_74HC4514_Pin|A1_74HC4514_Pin|TIC12400_EN_WAKE_Pin
                          |TPS1H100_DIAG_EN_Pin, GPIO_PIN_RESET);

  /* Active-low decoder enable must be high before its pin becomes an output. */
  HAL_GPIO_WritePin(GPIOA, EN_74HC4514__1_Pin, GPIO_PIN_SET);

  /*Configure GPIO pins : LED_ERROR_Pin A2_74HC4514_Pin A3_74HC4514_Pin EN_74HC4514__2_Pin
                           TPS1H100_IN___MASTER_SW_EN_Pin LED_STATUS_Pin */
  GPIO_InitStruct.Pin = LED_ERROR_Pin|A2_74HC4514_Pin|A3_74HC4514_Pin|EN_74HC4514__2_Pin
                          |TPS1H100_IN___MASTER_SW_EN_Pin|LED_STATUS_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /*Configure GPIO pins : DIP_ADDR2_Pin DIP_ADDR3_Pin */
  GPIO_InitStruct.Pin = DIP_ADDR2_Pin|DIP_ADDR3_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pin : TEST_N_Pin */
  GPIO_InitStruct.Pin = TEST_N_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(TEST_N_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : A0_74HC4514_Pin A1_74HC4514_Pin TIC12400_EN_WAKE_Pin EN_74HC4514__1_Pin
                           TPS1H100_DIAG_EN_Pin */
  GPIO_InitStruct.Pin = A0_74HC4514_Pin|A1_74HC4514_Pin|TIC12400_EN_WAKE_Pin|EN_74HC4514__1_Pin
                          |TPS1H100_DIAG_EN_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pins : DIP_ADDR0_Pin DIP_ADDR1_Pin */
  GPIO_InitStruct.Pin = DIP_ADDR0_Pin|DIP_ADDR1_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pin : TIC12400_INT_N_Pin */
  /* INT_N is active-low: assert on the FALLING edge (datasheet contract). */
  GPIO_InitStruct.Pin = TIC12400_INT_N_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(TIC12400_INT_N_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : SPARE_Pin SPAREB7_Pin */
  GPIO_InitStruct.Pin = SPARE_Pin|SPAREB7_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /* EXTI interrupt init*/
  HAL_NVIC_SetPriority(EXTI4_15_IRQn, 3, 0);
  HAL_NVIC_EnableIRQ(EXTI4_15_IRQn);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/**
  * @brief TIM16 Initialization Function (independent channel hard-timeout).
  * @note  1 kHz time base (1 ms/tick). One-pulse mode so the counter stops
  *        itself after firing the hard cutoff. Clock and NVIC are configured
  *        here to avoid regenerating the .ioc for this safety-only timer.
  * @retval None
  */
static void MX_TIM16_Init(void)
{
  __HAL_RCC_TIM16_CLK_ENABLE();

  htim16.Instance = TIM16;
  htim16.Init.Prescaler = 16000U - 1U;           /* 16 MHz -> 1 kHz (1 ms). */
  htim16.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim16.Init.Period = HARD_SAFETY_LIMIT_MS - 1U;
  htim16.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim16.Init.RepetitionCounter = 0U;
  htim16.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim16) != HAL_OK)
  {
    Error_Handler();
  }

  /* One-pulse mode: the cutoff is a single-shot event per pulse. */
  htim16.Instance->CR1 |= TIM_CR1_OPM;

  HAL_NVIC_SetPriority(TIM16_IRQn, 2, 0);
  HAL_NVIC_EnableIRQ(TIM16_IRQn);
}

/* USER CODE END 4 */

/**
  * @brief  Period elapsed callback in non blocking mode
  * @note   This function is called  when TIM7 interrupt took place, inside
  * HAL_TIM_IRQHandler(). It makes a direct call to HAL_IncTick() to increment
  * a global variable "uwTick" used as application time base.
  * @param  htim : TIM handle
  * @retval None
  */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  /* USER CODE BEGIN Callback 0 */

  /* USER CODE END Callback 0 */
  if (htim->Instance == TIM7)
  {
    HAL_IncTick();
  }
  /* USER CODE BEGIN Callback 1 */
  else if (htim->Instance == TIM16)
  {
    /* Independent hard-timeout expired: force the power path off. */
    Channel_HardTimeoutISR();
  }
  /* USER CODE END Callback 1 */
}

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  Outputs_ForceSafeState();
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */

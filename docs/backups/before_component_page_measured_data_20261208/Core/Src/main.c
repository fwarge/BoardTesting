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
#include "adc.h"
#include "dma.h"
#include "tim.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "ADCs.h"
#include "FFT.h"
#include "Backup_SRAM.h"
#include "tjc_usart_hmi.h"
#include "AD9910.h"
#include "SYS.h"
#include "Delay.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define INPUT_LOAD_BUTTON_DEBOUNCE_MS (30U)

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
fft_result_t  ADCs_FFT_Result BACKUP_SRAM_DATA;              // 用于保存 ADC 最近一次 FFT 结果
MeasurementMode_t CurrentMeasurementMode = MEASUREMENT_MODE_CONVENTIONAL;
static bool InputLoad_Matched = true;
static GPIO_PinState InputLoadButton_RawState = GPIO_PIN_SET;
static GPIO_PinState InputLoadButton_StableState = GPIO_PIN_SET;
static uint32_t InputLoadButton_LastChangeTick;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */
static void InputLoad_SetMatched(bool matched);
static void InputLoadButton_Init(void);
static void InputLoadButton_Process(void);

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
void MeasurementMode_Set(MeasurementMode_t mode)
{
  bool mode_changed;

  if(mode != MEASUREMENT_MODE_CONVENTIONAL &&
     mode != MEASUREMENT_MODE_ANTI_INTERFERENCE)
  {
    return;
  }

  mode_changed = CurrentMeasurementMode != mode;
  CurrentMeasurementMode = mode;
  HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6|GPIO_PIN_7, GPIO_PIN_SET);
  HAL_GPIO_WritePin(GPIOB,
                    (mode == MEASUREMENT_MODE_ANTI_INTERFERENCE) ?
                    GPIO_PIN_6 : GPIO_PIN_7,
                    GPIO_PIN_RESET);
  if(mode_changed) FFT_ResultAverage_Reset();
}

static void InputLoad_SetMatched(bool matched)
{
  bool load_changed;
  float32_t calibration_factor = matched ? 1.0f : 0.5f;

  load_changed = InputLoad_Matched != matched ||
                 FFT_50OhmCalibrationFactor != calibration_factor;
  InputLoad_Matched = matched;
  FFT_50OhmCalibrationFactor = calibration_factor;
  HAL_GPIO_WritePin(GPIOD, GPIO_PIN_8,
                    matched ? GPIO_PIN_RESET : GPIO_PIN_SET);
  if(load_changed) FFT_ResultAverage_Reset();
}

static void InputLoadButton_Init(void)
{
  InputLoadButton_RawState = HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_0);
  InputLoadButton_StableState = InputLoadButton_RawState;
  InputLoadButton_LastChangeTick = HAL_GetTick();
}

static void InputLoadButton_Process(void)
{
  GPIO_PinState raw_state = HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_0);
  uint32_t current_tick = HAL_GetTick();

  if(raw_state != InputLoadButton_RawState)
  {
    InputLoadButton_RawState = raw_state;
    InputLoadButton_LastChangeTick = current_tick;
  }

  if(raw_state == InputLoadButton_StableState ||
     (uint32_t)(current_tick - InputLoadButton_LastChangeTick) <
     INPUT_LOAD_BUTTON_DEBOUNCE_MS)
  {
    return;
  }

  InputLoadButton_StableState = raw_state;
  if(InputLoadButton_StableState == GPIO_PIN_RESET)
  {
    InputLoad_SetMatched(!InputLoad_Matched);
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

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */
  if(!Backup_SRAM_Init()) Error_Handler();
  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_ADC1_Init();
  MX_ADC2_Init();
  MX_ADC3_Init();
  MX_TIM8_Init();
  MX_USART1_UART_Init();
  MX_USART2_UART_Init();
  MX_USART6_UART_Init();
  /* USER CODE BEGIN 2 */
  InputLoadButton_Init();
  // delay_init(168);                  // 初始化延时函数(传入的参数为开发板实际使用的主频(MHZ))
  // delay_ms(300);                    // 延时一会儿，等待上电稳定
  // AD9910_Init();                    // DDS 初始化
  // AD9910_Sine_Output(1000000, 200);   // 输出干扰正弦波
  if(!ADCs_Init()) Error_Handler(); // 三个 ADC 初始化
  FFT_Init();                       // FFT 初始化
  InputLoad_SetMatched(true);
  MeasurementMode_Set(MEASUREMENT_MODE_CONVENTIONAL);

  TJC_Init();
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  // HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6, GPIO_PIN_RESET);
  while (1)
  {
    InputLoadButton_Process();// 按键切换阻抗匹配状态
    TJC_Rx_Process();         // 串口屏发送数据接收线程
    ADCs_ConvData_Process();  // ADC 采样数据线程
    if(ADCs_ConvData_Ready)
    {
      uint32_t phase_cycles = DWT->CYCCNT;
      bool phase_handled = FFT_PhaseWindow_Process(ADCs_ConvCpltData_Buf,
                           ADCs_SampleRate_Hz, ADCs_BlockSequence, HAL_GetTick());
      if(phase_handled)
      {
        FFT_PhaseWindow_RecordCycles(DWT->CYCCNT - phase_cycles);
      }
      else
      {
        bool fft_ready;
        bool spectrum_ready;
        bool component_phase_ready;
        // USART1_Tx_Process(ADCs_ConvCpltData_Buf, ADCs_TX_LEN); // 打印采样数据

        fft_ready = FFT_FreqSpec_Process(ADCs_ConvCpltData_Buf, ADCs_SampleRate_Hz);
        if(fft_ready)
        {
          FFT_Calibration_Print(ADCs_ConvCpltData_Buf, ADCs_BlockSequence); // 常规模式校准接口,串口1发送CAL数据
          FFT_AntiInterferenceCalibration_Print(ADCs_ConvCpltData_Buf, ADCs_BlockSequence); // 抗干扰模式校准接口,串口1发送ACAL数据
          // FFT_Result_Print(&FFT_SpecAnalyzer_Result);// 打印频谱分析结果
        }
        FFT_PhaseWindow_ObserveFullFrame(fft_ready, ADCs_ConvCpltData_Buf,
                          ADCs_SampleRate_Hz, ADCs_BlockSequence, HAL_GetTick());
        spectrum_ready = FFT_MagSpec_Process(ADCs_ConvCpltData_Buf, FFT_WINDOW_FLAT_TOP); // 计算幅值谱
        FFT_PhaseWindow_Print(HAL_GetTick());
        component_phase_ready = CurrentMeasurementMode == MEASUREMENT_MODE_ANTI_INTERFERENCE ||
                                FFT_PhaseWindow_ApplyForDisplay();
        if(fft_ready) ADCs_FFT_Result = FFT_SpecAnalyzer_Result; // 获取频谱分析结果
        if(spectrum_ready)
        {
          TJC_Display_Process(component_phase_ready);// 串口屏显示测量值和波形图、频谱图
          // USART1_Tx_Process(FFT_MagSpec_Buf, FFT_LEN / 2U + 1U); // 打印幅值谱
        }
      }

      ADCs_ConvData_Release();  // 释放 ADC 线程
    }
    FFT_PhaseWindow_Print(HAL_GetTick()); // 无新 ADC 块时也检查相位窗口超时

    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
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
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 4;
  RCC_OscInitStruct.PLL.PLLN = 168;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 4;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  Backup_SRAM_SaveSoftwareFault(BACKUP_SRAM_FAULT_ERROR_HANDLER);
  __DSB();
  NVIC_SystemReset();
  while (1) {}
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

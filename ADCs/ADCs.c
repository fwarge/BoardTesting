#include <string.h>
#include "main.h"
#include "adc.h"
#include "dma.h"
#include "tim.h"
#include "usart.h"
#include "ADCs.h"
#include "Backup_SRAM.h"

#if defined(__CC_ARM)
#define ADCs_CCM_DATA __attribute__((section("ADCs_CCM"), zero_init))
#elif defined(__GNUC__)
#define ADCs_CCM_DATA __attribute__((section("ADCs_CCM")))
#else
#define ADCs_CCM_DATA
#endif

#define ADCs_CODE_TO_MV                    (3300.0f / 4096.0f)

typedef enum
{
    ADCs_BUFFER_FREE = 0U,
    ADCs_BUFFER_READY,
    ADCs_BUFFER_ACTIVE
} ADCs_BufferState_t;

static float32_t        ADCs_Frame_Buf[ADCs_DMA_BLOCK_COUNT][ADCs_FRAME_LEN] ADCs_CCM_DATA; // DMA Ping/Pong 块对应的双浮点帧缓冲区
float32_t              *ADCs_ConvCpltData_Buf = ADCs_Frame_Buf[0]; // 当前完整连续 ADC 帧,单位 mV
float32_t              *ADCs_Data_Ptr = ADCs_Frame_Buf[0];        // 当前完整连续 ADC 帧的通用数据指针
uint32_t                ADCs_SampleRate_Hz = ADCs_FS_MAX;          // 生成当前连续帧时使用的实际采样率
uint32_t                ADCs_RequestedSampleRate_Hz = ADCs_FS_MAX; // 根据目标频率申请的下一采样率
uint32_t                ADCs_InterleaveDelayCycles;                // 当前三ADC相邻交错采样延迟
uint32_t                ADCs_BlockSequence;                        // 当前交付主循环的数据块序号
uint32_t                ADCs_BlockTimestampCycles;                 // 当前块最后一个采样点附近的 DWT CPU 周期时间戳
__IO uint32_t           ADCs_DMA_OverrunCount;                     // Ping/Pong 软件缓冲区忙导致的 DMA 丢块累计数
__IO uint32_t           ADCs_ErrorCode;                            // ADC 启动和运行错误位
bool                    ADCs_ConvData_Ready;                       // 主循环读取完成并释放当前帧后清零

static __IO uint32_t    ADCs_DMA_Buf[ADCs_DMA_BUF_SIZE];          // DMA 循环缓冲区,前后半区分别作为 Ping 和 Pong
static __IO uint8_t     ADCs_BufferState[ADCs_DMA_BLOCK_COUNT];   // 每个软件帧缓冲区的空闲、就绪或占用状态
static __IO uint32_t    ADCs_BufferSequence[ADCs_DMA_BLOCK_COUNT];// 每个就绪块对应的连续 DMA 序号
static __IO uint32_t    ADCs_BufferTimestamp[ADCs_DMA_BLOCK_COUNT];// 每个就绪块完成采集时的 DWT 周期时间戳
static __IO uint32_t    ADCs_BufferSampleRate[ADCs_DMA_BLOCK_COUNT];// 每个就绪块实际采集时使用的采样率
static __IO uint32_t    ADCs_DMA_Sequence;                        // 每完成一个 DMA 半块递增一次
static uint8_t          ADCs_ActiveBlock = ADCs_DMA_BLOCK_COUNT;  // 当前交付主循环的块索引,等于块数表示无活动块
#if USART1_TX_DEBUG_ENABLE
static char             USART1_Tx_Buf[ADCs_TX_BUF_SIZE] BACKUP_SRAM_DATA;// USART1 的 ASCII 发送缓冲区
#endif
static uint32_t         ADCs_CurrentSampleRate = ADCs_FS_MAX;     // 当前实际采样率
static __IO bool        ADCs_RateChangePending;
static uint32_t         ADCs_PendingPrescaler;
static uint32_t         ADCs_PendingPeriod;
static uint32_t         ADCs_PendingSampleRate;
static uint32_t         ADCs_PendingInterleaveDelay;
static uint32_t         ADCs_Diagnostic_LastTick;                  // 上一次 ADC 诊断打印时刻

static void ADCs_ApplyPendingSampleRate(void);

/* DMA 回调只把稳定半区快速复制到对应软件帧的前半区,浮点展开留给主循环执行 */
static void ADCs_DMA_BlockComplete(uint8_t block_index, uint32_t dma_word_offset)
{
    uint32_t sequence = ADCs_DMA_Sequence++;
    uint32_t timestamp_cycles = DWT->CYCCNT;
    uint32_t block_sample_rate = ADCs_CurrentSampleRate;

    if(ADCs_BufferState[block_index] != ADCs_BUFFER_FREE)
    {
        ADCs_DMA_OverrunCount++;
        ADCs_ApplyPendingSampleRate();
        return;
    }

    memcpy(ADCs_Frame_Buf[block_index],
           (const void *)&ADCs_DMA_Buf[dma_word_offset],
           ADCs_DMA_WORDS_PER_BLOCK * sizeof(uint32_t));
    ADCs_BufferSequence[block_index] = sequence;
    ADCs_BufferTimestamp[block_index] = timestamp_cycles;
    ADCs_BufferSampleRate[block_index] = block_sample_rate;
    __DMB();
    ADCs_BufferState[block_index] = ADCs_BUFFER_READY;
    ADCs_ApplyPendingSampleRate();
}

/* DMA 前半区填满时发布 Ping 连续块 */
void HAL_ADC_ConvHalfCpltCallback(ADC_HandleTypeDef *hadc)
{
    if(hadc->Instance == ADC1)
    {
        ADCs_DMA_BlockComplete(ADCs_PING_BLOCK_INDEX, 0U);
    }
}

/* DMA 后半区填满时发布 Pong 连续块 */
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
    if(hadc->Instance == ADC1)
    {
        ADCs_DMA_BlockComplete(ADCs_PONG_BLOCK_INDEX, ADCs_DMA_WORDS_PER_BLOCK);
    }
}

void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *hadc)
{
    if(hadc->Instance == ADC1 || hadc->Instance == ADC2 ||
       hadc->Instance == ADC3)
    {
        ADCs_ErrorCode |= ADCs_ERROR_RUNTIME;
    }
}

/* 根据目标总采样率计算 TIM8 的 PSC 和 ARR,并记录分频后的真实采样率 */
static void ADCs_CalculateSampleRate(uint32_t sample_rate_hz,
                                     uint32_t *prescaler,
                                     uint32_t *period,
                                     uint32_t *actual_sample_rate_hz,
                                     uint32_t *interleave_delay_cycles)
{
    uint32_t total;
    uint32_t psc;
    uint32_t arr;
    uint32_t delay_cycles;

    if(sample_rate_hz > ADCs_FS_MAX) sample_rate_hz = ADCs_FS_MAX;
    if(sample_rate_hz < ADCs_FS_MIN) sample_rate_hz = ADCs_FS_MIN;

    /* 每次 TIM8 触发产生 3 个交替采样点,向上取整保证实际采样率不高于目标值 */
    total = (uint32_t)((3ULL * ADCs_TIM_CLK + sample_rate_hz - 1U) / sample_rate_hz);
    if(total < 60U) total = 60U;

    psc = (total + 65535U) / 65536U;
    arr = total / psc;

    *prescaler = psc;
    *period = arr;
    *actual_sample_rate_hz =
        (uint32_t)(3ULL * ADCs_TIM_CLK / ((uint64_t)psc * arr));
    delay_cycles = (uint32_t)(((uint64_t)psc * arr * ADCs_ADC_CLK +
                               (3ULL * ADCs_TIM_CLK) / 2ULL) /
                              (3ULL * ADCs_TIM_CLK));
    if(delay_cycles < ADCs_INTERLEAVE_DELAY_MIN_CYCLES)
        delay_cycles = ADCs_INTERLEAVE_DELAY_MIN_CYCLES;
    if(delay_cycles > ADCs_INTERLEAVE_DELAY_MAX_CYCLES)
        delay_cycles = ADCs_INTERLEAVE_DELAY_MAX_CYCLES;
    *interleave_delay_cycles = delay_cycles;
}

static void ADCs_SetSampleRate(uint32_t sample_rate_hz)
{
    uint32_t prescaler;
    uint32_t period;
    uint32_t interleave_delay_cycles;

    ADCs_CalculateSampleRate(sample_rate_hz, &prescaler, &period,
                             &ADCs_CurrentSampleRate,
                             &interleave_delay_cycles);
    __HAL_TIM_SET_PRESCALER(&htim8, prescaler - 1U);
    __HAL_TIM_SET_AUTORELOAD(&htim8, period - 1U);
    MODIFY_REG(ADC123_COMMON->CCR, ADC_CCR_DELAY,
               (interleave_delay_cycles - ADCs_INTERLEAVE_DELAY_MIN_CYCLES) <<
               ADC_CCR_DELAY_Pos);
    ADCs_InterleaveDelayCycles = interleave_delay_cycles;
    ADCs_RequestedSampleRate_Hz = ADCs_CurrentSampleRate;
}

static void ADCs_ApplyPendingSampleRate(void)
{
    if(!ADCs_RateChangePending) return;

    __HAL_TIM_SET_PRESCALER(&htim8, ADCs_PendingPrescaler - 1U);
    __HAL_TIM_SET_AUTORELOAD(&htim8, ADCs_PendingPeriod - 1U);
    MODIFY_REG(ADC123_COMMON->CCR, ADC_CCR_DELAY,
               (ADCs_PendingInterleaveDelay - ADCs_INTERLEAVE_DELAY_MIN_CYCLES) <<
               ADC_CCR_DELAY_Pos);
    ADCs_CurrentSampleRate = ADCs_PendingSampleRate;
    ADCs_InterleaveDelayCycles = ADCs_PendingInterleaveDelay;
    ADCs_RateChangePending = false;
}

void ADCs_RequestSampleRateForFrequency(uint32_t frequency_hz)
{
    uint32_t target_sample_rate_hz;
    uint32_t prescaler;
    uint32_t period;
    uint32_t actual_sample_rate_hz;
    uint32_t interleave_delay_cycles;
    uint32_t reference_sample_rate_hz;
    uint32_t difference;
    uint32_t primask;

    if(frequency_hz == 0U) return;

    target_sample_rate_hz = (uint32_t)((uint64_t)frequency_hz *
                                       ADCs_SAMPLES_PER_PERIOD_TARGET);
    ADCs_CalculateSampleRate(target_sample_rate_hz, &prescaler, &period,
                             &actual_sample_rate_hz,
                             &interleave_delay_cycles);
    reference_sample_rate_hz = ADCs_RateChangePending ?
                               ADCs_PendingSampleRate : ADCs_CurrentSampleRate;
    difference = (actual_sample_rate_hz > reference_sample_rate_hz) ?
                 (actual_sample_rate_hz - reference_sample_rate_hz) :
                 (reference_sample_rate_hz - actual_sample_rate_hz);
    if(difference <= reference_sample_rate_hz / ADCs_RATE_CHANGE_HYSTERESIS_DIV)
    {
        return;
    }

    primask = __get_PRIMASK();
    __disable_irq();
    ADCs_PendingPrescaler = prescaler;
    ADCs_PendingPeriod = period;
    ADCs_PendingSampleRate = actual_sample_rate_hz;
    ADCs_PendingInterleaveDelay = interleave_delay_cycles;
    ADCs_RequestedSampleRate_Hz = actual_sample_rate_hz;
    __DMB();
    ADCs_RateChangePending = true;
    __set_PRIMASK(primask);
}

/* 用带滞回的上升过中点计数粗测频率
   返回 0xFFFFFFFF 表示幅度过小,返回 0 表示有信号但一帧内周期数不足 */
#if 0
static uint32_t ADCs_MeasureFreq(void)
{
    float32_t vmin = 3300.0f;
    float32_t vmax = 0.0f;
    float32_t mid;
    float32_t hys;
    uint16_t i;
    uint16_t cnt = 0U;
    uint16_t i_first = 0U;
    uint16_t i_last = 0U;
    bool high;

    for(i = 0U; i < ADCs_FRAME_LEN; i++)
    {
        if(ADCs_ConvCpltData_Buf[i] < vmin) vmin = ADCs_ConvCpltData_Buf[i];
        if(ADCs_ConvCpltData_Buf[i] > vmax) vmax = ADCs_ConvCpltData_Buf[i];
    }
    if((vmax - vmin) < 150.0f) return 0xFFFFFFFFU;

    mid = (vmin + vmax) * 0.5f;
    hys = (vmax - vmin) * 0.125f;                       // 滞回带抑制中点附近噪声重复计数
    high = (ADCs_ConvCpltData_Buf[0] > mid);

    for(i = 1U; i < ADCs_FRAME_LEN; i++)
    {
        if(!high && ADCs_ConvCpltData_Buf[i] > (mid + hys))
        {
            high = true;
            if(cnt == 0U) i_first = i;
            i_last = i;
            cnt++;
        }
        else if(high && ADCs_ConvCpltData_Buf[i] < (mid - hys))
        {
            high = false;
        }
    }

    if(cnt < 2U) return 0U;
    return (uint32_t)((uint64_t)(cnt - 1U) * ADCs_CurrentSampleRate /
                      (uint32_t)(i_last - i_first));
}

/* 根据当前帧粗测频率调整下一帧采样率,使一帧至少显示 ADCs_PERIODs_MIN 个周期 */
static void ADCs_AutoTune(void)
{
    uint32_t frequency_hz;
    uint32_t target_sample_rate_hz;
    uint32_t difference;
    static uint8_t low_count;

    /* 改变采样率后跳过一帧测频,避免旧采样率残留数据导致再次误调 */
    if(ADCs_TuneSkip > 0U)
    {
        ADCs_TuneSkip--;
        return;
    }

    frequency_hz = ADCs_MeasureFreq();
    if(frequency_hz == 0xFFFFFFFFU) return;
    if(frequency_hz == 0U)
    {
        if(++low_count >= 2U && ADCs_CurrentSampleRate > ADCs_FS_MIN)
        {
            ADCs_SetSampleRate(ADCs_CurrentSampleRate / 8U);
            ADCs_TuneSkip = 1U;
            low_count = 0U;
        }
        return;
    }

    low_count = 0U;
    target_sample_rate_hz = (uint32_t)((uint64_t)ADCs_FRAME_LEN * frequency_hz /
                                       ADCs_PERIODs_MIN);
    if(target_sample_rate_hz > ADCs_FS_MAX) target_sample_rate_hz = ADCs_FS_MAX;
    if(target_sample_rate_hz < ADCs_FS_MIN) target_sample_rate_hz = ADCs_FS_MIN;

    difference = (target_sample_rate_hz > ADCs_CurrentSampleRate) ?
                 (target_sample_rate_hz - ADCs_CurrentSampleRate) :
                 (ADCs_CurrentSampleRate - target_sample_rate_hz);
    if(difference > ADCs_CurrentSampleRate / 50U)
    {
        ADCs_SetSampleRate(target_sample_rate_hz);
        ADCs_TuneSkip = 1U;
    }
}
#endif

/* 启动三 ADC 交替采样、循环 DMA Ping/Pong 缓冲区和 TIM8 采样触发 */
bool ADCs_Init(void)
{
    uint8_t block_index;

    for(block_index = 0U; block_index < ADCs_DMA_BLOCK_COUNT; block_index++)
    {
        ADCs_BufferState[block_index] = ADCs_BUFFER_FREE;
        ADCs_BufferSequence[block_index] = 0U;
        ADCs_BufferTimestamp[block_index] = 0U;
        ADCs_BufferSampleRate[block_index] = ADCs_FS_MIN;
    }
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    ADCs_ActiveBlock = ADCs_DMA_BLOCK_COUNT;
    ADCs_DMA_Sequence = 0U;
    ADCs_BlockSequence = 0U;
    ADCs_BlockTimestampCycles = 0U;
    ADCs_DMA_OverrunCount = 0U;
    ADCs_ErrorCode = 0U;
    ADCs_RateChangePending = false;
    ADCs_ConvData_Ready = false;
    ADCs_ConvCpltData_Buf = ADCs_Frame_Buf[0];
    ADCs_Data_Ptr = ADCs_Frame_Buf[0];

    ADCs_SetSampleRate(ADCs_FS_START);
    ADCs_SampleRate_Hz = ADCs_CurrentSampleRate;
    hadc1.Init.DMAContinuousRequests = ENABLE;

    if(HAL_ADC_Start(&hadc2) != HAL_OK)
    {
        ADCs_ErrorCode |= ADCs_ERROR_ADC2_START;
        return false;
    }
    if(HAL_ADC_Start(&hadc3) != HAL_OK)
    {
        ADCs_ErrorCode |= ADCs_ERROR_ADC3_START;
        (void)HAL_ADC_Stop(&hadc2);
        return false;
    }
    if(HAL_ADCEx_MultiModeStart_DMA(&hadc1, (uint32_t *)ADCs_DMA_Buf,
                                    ADCs_DMA_BUF_SIZE) != HAL_OK)
    {
        ADCs_ErrorCode |= ADCs_ERROR_MULTIMODE_DMA_START;
        (void)HAL_ADC_Stop(&hadc3);
        (void)HAL_ADC_Stop(&hadc2);
        return false;
    }
    if(HAL_TIM_Base_Start(&htim8) != HAL_OK)
    {
        ADCs_ErrorCode |= ADCs_ERROR_TRIGGER_TIMER_START;
        (void)HAL_ADCEx_MultiModeStop_DMA(&hadc1);
        (void)HAL_ADC_Stop(&hadc3);
        (void)HAL_ADC_Stop(&hadc2);
        return false;
    }

    return true;
}

/* 非阻塞获取序号最早的就绪 Ping/Pong 块并把打包数据原地展开为 float32_t mV */
void ADCs_ConvData_Process(void)
{
    uint8_t selected_block = ADCs_DMA_BLOCK_COUNT;
    uint16_t index;

    if(ADCs_ConvData_Ready || ADCs_ActiveBlock < ADCs_DMA_BLOCK_COUNT) return;

    if(ADCs_BufferState[ADCs_PING_BLOCK_INDEX] == ADCs_BUFFER_READY &&
       ADCs_BufferState[ADCs_PONG_BLOCK_INDEX] == ADCs_BUFFER_READY)
    {
        selected_block = ((int32_t)(ADCs_BufferSequence[ADCs_PING_BLOCK_INDEX] -
                                    ADCs_BufferSequence[ADCs_PONG_BLOCK_INDEX]) < 0) ?
                         ADCs_PING_BLOCK_INDEX : ADCs_PONG_BLOCK_INDEX;
    }
    else if(ADCs_BufferState[ADCs_PING_BLOCK_INDEX] == ADCs_BUFFER_READY)
    {
        selected_block = ADCs_PING_BLOCK_INDEX;
    }
    else if(ADCs_BufferState[ADCs_PONG_BLOCK_INDEX] == ADCs_BUFFER_READY)
    {
        selected_block = ADCs_PONG_BLOCK_INDEX;
    }

    if(selected_block >= ADCs_DMA_BLOCK_COUNT) return;

    ADCs_BufferState[selected_block] = ADCs_BUFFER_ACTIVE;
    ADCs_ActiveBlock = selected_block;
    ADCs_BlockSequence = ADCs_BufferSequence[selected_block];
    ADCs_BlockTimestampCycles = ADCs_BufferTimestamp[selected_block];
    ADCs_SampleRate_Hz = ADCs_BufferSampleRate[selected_block];
    ADCs_ConvCpltData_Buf = ADCs_Frame_Buf[selected_block];
    ADCs_Data_Ptr = ADCs_ConvCpltData_Buf;

    /* 从后向前把每个 uint32_t 的两个12位采样点原地展开,避免覆盖尚未读取的打包字 */
    for(index = ADCs_DMA_WORDS_PER_BLOCK; index > 0U; index--)
    {
        uint32_t packed_data;

        memcpy(&packed_data, &ADCs_ConvCpltData_Buf[index - 1U], sizeof(packed_data));

        ADCs_ConvCpltData_Buf[ADCs_DMA_PACKED_SAMPLES_PER_WORD * index - 2U] =
            (float32_t)(packed_data & 0x0000FFFFU) *
            (ADCs_CODE_TO_MV / ADCs_ANALOG_FRONTEND_GAIN);
        ADCs_ConvCpltData_Buf[ADCs_DMA_PACKED_SAMPLES_PER_WORD * index - 1U] =
            (float32_t)((packed_data >> 16U) & 0x0000FFFFU) *
            (ADCs_CODE_TO_MV / ADCs_ANALOG_FRONTEND_GAIN);
    }

    ADCs_ConvData_Ready = true;                         // 通知主循环可以启动 DPLL、FFT、Tx 或 DAC
}

/* 当前 ADC 块的 DPLL、FFT、Tx 和 DAC 全部结束后释放对应 Ping/Pong 软件缓冲区 */
void ADCs_ConvData_Release(void)
{
    ADCs_ConvData_Ready = false;
    if(ADCs_ActiveBlock < ADCs_DMA_BLOCK_COUNT)
    {
        ADCs_BufferState[ADCs_ActiveBlock] = ADCs_BUFFER_FREE;
        ADCs_ActiveBlock = ADCs_DMA_BLOCK_COUNT;
    }
}

void ADCs_Diagnostic_Print(const float32_t *samples,
                           uint32_t block_sequence,
                           uint32_t sample_rate_hz)
{
#if USART1_TX_DEBUG_ENABLE
    float32_t sum[ADCs_DIAGNOSTIC_CHANNEL_COUNT] = {0.0f};
    float32_t mean[ADCs_DIAGNOSTIC_CHANNEL_COUNT] = {0.0f};
    float32_t minimum[ADCs_DIAGNOSTIC_CHANNEL_COUNT] =
        {3.402823466e+38f, 3.402823466e+38f, 3.402823466e+38f};
    float32_t maximum[ADCs_DIAGNOSTIC_CHANNEL_COUNT] =
        {-3.402823466e+38f, -3.402823466e+38f, -3.402823466e+38f};
    float32_t square_sum[ADCs_DIAGNOSTIC_CHANNEL_COUNT] = {0.0f};
    uint32_t count[ADCs_DIAGNOSTIC_CHANNEL_COUNT] = {0U};
    uint32_t current_tick;
    uint16_t frame_start_channel;
    uint16_t i;
    uint16_t channel;
    char text[192];
    int length;

    if(samples == NULL) return;
    current_tick = HAL_GetTick();
    if((uint32_t)(current_tick - ADCs_Diagnostic_LastTick) <
       ADCs_DIAGNOSTIC_PERIOD_MS)
    {
        return;
    }
    ADCs_Diagnostic_LastTick = current_tick;

    frame_start_channel =
        (uint16_t)(block_sequence % ADCs_DIAGNOSTIC_CHANNEL_COUNT);
    for(i = 0U; i < ADCs_FRAME_LEN; i++)
    {
        channel = (uint16_t)((frame_start_channel + i) %
                             ADCs_DIAGNOSTIC_CHANNEL_COUNT);
        sum[channel] += samples[i];
        count[channel]++;
        if(samples[i] < minimum[channel]) minimum[channel] = samples[i];
        if(samples[i] > maximum[channel]) maximum[channel] = samples[i];
    }

    for(channel = 0U; channel < ADCs_DIAGNOSTIC_CHANNEL_COUNT; channel++)
    {
        if(count[channel] > 0U)
            mean[channel] = sum[channel] / (float32_t)count[channel];
    }

    for(i = 0U; i < ADCs_FRAME_LEN; i++)
    {
        float32_t ac_value;

        channel = (uint16_t)((frame_start_channel + i) %
                             ADCs_DIAGNOSTIC_CHANNEL_COUNT);
        ac_value = samples[i] - mean[channel];
        square_sum[channel] += ac_value * ac_value;
    }

    length = snprintf(text, sizeof(text),
                      "[ADC_DIAG] seq=%lu, fs=%luHz, raw=%u\r\n",
                      (unsigned long)block_sequence,
                      (unsigned long)sample_rate_hz,
                      (unsigned int)ADCs_DIAGNOSTIC_RAW_COUNT);
    if(length > 0)
    {
        if(length >= (int)sizeof(text)) length = sizeof(text) - 1U;
        (void)HAL_UART_Transmit(&huart1, (uint8_t *)text,
                                (uint16_t)length, 100U);
    }

    for(channel = 0U; channel < ADCs_DIAGNOSTIC_CHANNEL_COUNT; channel++)
    {
        float32_t rms = 0.0f;

        if(count[channel] > 0U)
            (void)arm_sqrt_f32(square_sum[channel] / (float32_t)count[channel],
                               &rms);
        length = snprintf(text, sizeof(text),
                          "ADC%u mean=%.3fmV, min=%.3fmV, max=%.3fmV, rms=%.3fmV, n=%lu\r\n",
                          (unsigned int)(channel + 1U),
                          (double)mean[channel],
                          (double)minimum[channel],
                          (double)maximum[channel],
                          (double)rms,
                          (unsigned long)count[channel]);
        if(length > 0)
        {
            if(length >= (int)sizeof(text)) length = sizeof(text) - 1U;
            (void)HAL_UART_Transmit(&huart1, (uint8_t *)text,
                                    (uint16_t)length, 100U);
        }
    }

    length = snprintf(text, sizeof(text), "[RAW_BEGIN]\r\n");
    if(length > 0)
        (void)HAL_UART_Transmit(&huart1, (uint8_t *)text,
                                (uint16_t)length, 100U);

    for(i = 0U;
        i < ADCs_DIAGNOSTIC_RAW_COUNT;
        i += ADCs_DIAGNOSTIC_VALUES_PER_LINE)
    {
        uint16_t line_index;
        uint16_t offset = 0U;

        length = snprintf(text, sizeof(text), "RAW[%03u]", (unsigned int)i);
        if(length <= 0) continue;
        offset = (uint16_t)length;
        for(line_index = 0U;
            line_index < ADCs_DIAGNOSTIC_VALUES_PER_LINE &&
            (uint16_t)(i + line_index) < ADCs_DIAGNOSTIC_RAW_COUNT &&
            offset < sizeof(text);
            line_index++)
        {
            length = snprintf(&text[offset], sizeof(text) - offset,
                              ",%.3f", (double)samples[i + line_index]);
            if(length <= 0) break;
            if(length >= (int)(sizeof(text) - offset))
            {
                offset = sizeof(text) - 1U;
                break;
            }
            offset = (uint16_t)(offset + length);
        }
        if(offset + 2U < sizeof(text))
        {
            text[offset++] = '\r';
            text[offset++] = '\n';
            text[offset] = '\0';
        }
        (void)HAL_UART_Transmit(&huart1, (uint8_t *)text, offset, 100U);
    }

    length = snprintf(text, sizeof(text), "[RAW_END]\r\n");
    if(length > 0)
        (void)HAL_UART_Transmit(&huart1, (uint8_t *)text,
                                (uint16_t)length, 100U);
#else
    (void)samples;
    (void)block_sequence;
    (void)sample_rate_hz;
#endif
}

/* 把 float32_t 数组格式化为每行一个 %.3f 的 ASCII 数据,再由 USART1 分块阻塞发出
   调试关闭时函数为空操作,不会分配内部发送缓冲区 */
void USART1_Tx_Process(const float32_t *data, uint16_t length)
{
#if USART1_TX_DEBUG_ENABLE
    uint16_t index;
    uint32_t tx_length = 0U;
    char tx_line[64];

    if(data == NULL || length == 0U) return;
    if(huart1.gState != HAL_UART_STATE_READY) return;

    /* 逐点格式化并装入固定小缓冲区,缓冲区满后立即阻塞发送当前分块 */
    for(index = 0U; index < length; index++)
    {
        int written = snprintf(tx_line, sizeof(tx_line), "%.3f\n", (double)data[index]);

        if(written < 0 || (uint32_t)written >= sizeof(tx_line)) return;
        if(tx_length + (uint32_t)written > ADCs_TX_BUF_SIZE)
        {
            if(HAL_UART_Transmit(&huart1, (uint8_t *)USART1_Tx_Buf,
                                 (uint16_t)tx_length, 1000U) != HAL_OK) return;
            tx_length = 0U;
        }

        memcpy(&USART1_Tx_Buf[tx_length], tx_line, (uint32_t)written);
        tx_length += (uint32_t)written;
    }

    if(tx_length > 0U)
    {
        (void)HAL_UART_Transmit(&huart1, (uint8_t *)USART1_Tx_Buf,
                                (uint16_t)tx_length, 1000U);
    }
#else
    (void)data;
    (void)length;
#endif
}

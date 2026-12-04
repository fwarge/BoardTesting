#ifndef ADCS_H
#define ADCS_H

#include "main.h"

/* 注意事项
*触发采样的定时器时钟频率有变化时必须修改   ADCs_TIM_CLK 
* USART1 波特率有变化时必须修改  BAUD
*需要使用 USART1 时必须启用 USART1_TX_DEBUG_ENABLE
*/

/* —— 采样点数强相关参数 —— */
#define ADCs_SAMPLE_POINTS                 (4096U)              // 采样点数
#define ADCs_DMA_PACKED_SAMPLES_PER_WORD   (2U)                 // DMA 每个 uint32_t 打包两个12位采样点
#define ADCs_DMA_WORDS_PER_BLOCK           (ADCs_SAMPLE_POINTS / ADCs_DMA_PACKED_SAMPLES_PER_WORD)                               // 每个 Ping/Pong 块对应的 uint32_t 数量
#define ADCs_DMA_BLOCK_COUNT               (2U)                 // DMA 循环缓冲区固定由 Ping 和 Pong 两块组成
#define ADCs_DMA_BUF_SIZE                  (ADCs_DMA_WORDS_PER_BLOCK * ADCs_DMA_BLOCK_COUNT) // DMA 循环缓冲区大小
#define ADCs_FRAME_LEN                     (ADCs_SAMPLE_POINTS) // 每帧处理的采样点数
#define ADCs_PING_BLOCK_INDEX              (0U)                 // DMA 前半块及对应软件帧缓冲区索引
#define ADCs_PONG_BLOCK_INDEX              (1U)                 // DMA 后半块及对应软件帧缓冲区索引

/* —— 动态调整采样率相关参数 —— */
#define ADCs_FS_MAX                        (2000000UL)          // 动态最高采样率
#define ADCs_FS_MIN                        (2000000UL)          // 动态最低采样率
#define ADCs_FS_START                      (2000000UL)          // 上电使用最高采样率,保证首次捕获和频率突变检测不发生混叠
#define ADCs_ANALOG_FRONTEND_GAIN          (1.0f)               // ADC 前端模拟电路电压增益
#define ADCs_TIM_CLK                       (168000000UL)        // 定时触发采样的TIM8时钟源频率,强相关于系统时钟配置
#define ADCs_ADC_CLK                       (14000000UL)         // 三ADC交错延迟使用的ADC时钟频率,强相关于APB2和ADC预分频配置
#define ADCs_INTERLEAVE_DELAY_MIN_CYCLES   (5U)                 // 三ADC交错模式允许的最小相邻采样延迟
#define ADCs_INTERLEAVE_DELAY_MAX_CYCLES   (20U)                // 三ADC交错模式允许的最大相邻采样延迟
#define ADCs_SAMPLES_PER_PERIOD_TARGET     (12U)                // 动态调采样率时的目标每周期采样点数
#define ADCs_RATE_CHANGE_HYSTERESIS_DIV    (16U)                // 采样率变化超过当前值的1/16时才切换

#define ADCs_ERROR_ADC2_START              (1UL << 0U)          // ADC2 启动失败
#define ADCs_ERROR_ADC3_START              (1UL << 1U)          // ADC3 启动失败
#define ADCs_ERROR_MULTIMODE_DMA_START     (1UL << 2U)          // ADC 多重模式 DMA 启动失败
#define ADCs_ERROR_TRIGGER_TIMER_START     (1UL << 3U)          // ADC 触发定时器启动失败
#define ADCs_ERROR_RUNTIME                 (1UL << 4U)          // ADC 或 DMA 运行期间报告错误

/* —— 非采样使用参数 —— */
#define USART1_TX_DEBUG_ENABLE             (1U)                 // USART1 调试开关宏
#define ADCs_TX_LEN                        (ADCs_SAMPLE_POINTS) // 发送点数跟随采样点数 
// #define ADCs_TX_LEN                        (256U)            // 自定义发送点数 
#define ADCs_TX_BUF_SIZE                   (1024U)              // USART1 分块格式化使用的 ASCII 临时缓冲区字节数
// #define ADCs_TX_BUF_SIZE                   (512U)            // 需要节省 Backup SRAM 且允许增加发送分块次数时启用
#define BAUD                               (921600UL)           // USART1 波特率
#define ADCs_DIAGNOSTIC_PERIOD_MS          (1000U)              // ADC 诊断信息打印周期
#define ADCs_DIAGNOSTIC_RAW_COUNT          (256U)               // 每次诊断打印的原始采样点数
#define ADCs_DIAGNOSTIC_CHANNEL_COUNT      (3U)                 // 三 ADC 交错通道数量
#define ADCs_DIAGNOSTIC_VALUES_PER_LINE    (8U)                 // 每行打印的原始采样点数

#if ((USART1_TX_DEBUG_ENABLE != 0U) && (USART1_TX_DEBUG_ENABLE != 1U))
#error "USART1_TX_DEBUG_ENABLE must be 0 or 1"
#endif /* USART1_TX_DEBUG_ENABLE */

#if ((ADCs_SAMPLE_POINTS % ADCs_DMA_PACKED_SAMPLES_PER_WORD) != 0U)
#error "ADCs_SAMPLE_POINTS must fit an integer number of packed DMA words"
#endif

#if (ADCs_DMA_BLOCK_COUNT != 2U)
#error "ADCs_DMA_BLOCK_COUNT must be two for Ping/Pong buffering"
#endif

#if ((ADCs_DMA_WORDS_PER_BLOCK * ADCs_DMA_PACKED_SAMPLES_PER_WORD) != ADCs_SAMPLE_POINTS)
#error "ADCs_DMA_WORDS_PER_BLOCK must unpack to ADCs_SAMPLE_POINTS"
#endif

#if (ADCs_DIAGNOSTIC_RAW_COUNT > ADCs_FRAME_LEN)
#error "ADCs_DIAGNOSTIC_RAW_COUNT must be less than or equal to ADCs_FRAME_LEN"
#endif

#if (ADCs_FS_MIN > ADCs_FS_MAX)
#error "ADCs_FS_MIN must be less than or equal to ADCs_FS_MAX"
#endif

#if ((ADCs_FS_START < ADCs_FS_MIN) || (ADCs_FS_START > ADCs_FS_MAX))
#error "ADCs_FS_START must be inside the ADC sample-rate range"
#endif

/* ADC 数据接口统一使用 float32_t,单位为 mV */
extern float32_t    *ADCs_ConvCpltData_Buf;           // 当前正在处理的 Ping/Pong 浮点帧(mV)
extern float32_t    *ADCs_Data_Ptr;                   // 与 ADCs_ConvCpltData_Buf 指向相同当前帧的通用数据接口
extern uint32_t      ADCs_SampleRate_Hz;              // 当前连续数据块的实际采样率(Hz)
extern uint32_t      ADCs_RequestedSampleRate_Hz;     // 根据最近测得频率申请的下一采样率(Hz)
extern uint32_t      ADCs_InterleaveDelayCycles;      // 当前三ADC相邻交错采样间隔,单位为ADC时钟周期
extern uint32_t      ADCs_BlockSequence;              // 当前连续数据块序号,正常情况下每帧递增1
extern uint32_t      ADCs_BlockTimestampCycles;       // 当前块最后一个采样点附近的 DWT CPU 周期时间戳
extern __IO uint32_t ADCs_DMA_OverrunCount;           // 软件未及时释放缓冲区导致丢弃的 DMA 块累计数
extern __IO uint32_t ADCs_ErrorCode;                   // ADC 启动和运行错误位
extern bool          ADCs_ConvData_Ready;             // 当前 Ping/Pong 浮点帧转换完成并可供主循环使用
/* ADCs_ConvData_Process 非阻塞获取最早就绪的 Ping/Pong 块并原地展开成 float32_t */
bool ADCs_Init(void);                                   // 启动三 ADC 交错采样、循环 DMA 和 TIM8 触发
void ADCs_ConvData_Process(void);                       // 获取并转换下一连续 Ping/Pong 数据块
void ADCs_ConvData_Release(void);                       // 当前块全部使用完毕后释放对应 Ping/Pong 软件缓冲区
/* USART1 调试开启时使用小缓冲区分块发送,传入数组可以位于普通 SRAM 或 CCM */
void ADCs_RequestSampleRateForFrequency(uint32_t frequency_hz); // 根据目标频率在DMA块边界更新采样率
void USART1_Tx_Process(const float32_t *data, uint16_t length); // USART1 发送一组数组数据
void ADCs_Diagnostic_Print(const float32_t *samples,
                           uint32_t block_sequence,
                           uint32_t sample_rate_hz);             // USART1 定期打印三 ADC 统计和原始采样点
#endif /* ADCS_H */

/**
 * tjc_usart_hmi.c — 陶晶驰串口屏移植说明
 *
 *  硬件(CubeMX)：
 *      1. 使能 USART 并开启全局中断
 *      2. 为 USART_RX 使能 DMA
 *          mdoe：      Normal
 *          Data Width：Byte
 *      3. 设置波特率为本项目宏定义 BAUD
 *  软件：
 *      1. 修改 tjc_usart_hmi.h 相关宏
 *      2. 主循环前调用 TJC_Init() 初始化串口屏
 *
 *  注：
 *      1. 所有发送 api 自动发送帧尾 0xFF 0xFF 0xFF
 *      2. 串口屏是小端模式
 *      3. 整型数值控件的传参只能是 int
 */

#include "main.h"
#include <string.h>
#include <stdio.h>
#include "tjc_usart_hmi.h"
#include "Backup_SRAM.h"
#include "ADCs.h"
#include "FFT.h"
#include "math.h"

static bool tjc_uart_tx_enqueue(const uint8_t *data, uint16_t length);

/* —— 多路串口重定向代码 —— */
UART_HandleTypeDef * g_printf_port = UART_SCREEN;   // 默认 printf 输出到串口屏

/* 运行时切换 printf 默认输出串口 */
void printf_redirect(UART_HandleTypeDef * port)
{
    g_printf_port = port;
}

/*---------------------------------------------------------------------------
 * fputc / _write 重定向
 *   - GCC            : 重写 _write
 *   - AC5 + microlib : 仅重写 fputc
 *   - AC5 + 标准C库  : 额外禁用 semihosting 并补全底层符号
 *---------------------------------------------------------------------------*/
#if defined(__GNUC__) && !defined(__CC_ARM) && !defined(__ARMCC_VERSION)

/* GCC: 重写 _write */
int _write(int fd, char *ptr, int len)
{
    (void)fd;
    if ((g_printf_port == TJC_UART_PORT) && (len > 0))
    {
        uint16_t tx_length = (len > 65535) ? 65535U : (uint16_t)len;
        (void)tjc_uart_tx_enqueue((const uint8_t *)ptr, tx_length);
        return len;
    }
    for (int i = 0; i < len; i++)
    {
        uart_send_byte(g_printf_port, (uint8_t)ptr[i]);
    }
    return len;
}

#else   /* AC5 (__CC_ARM) */

/* 未开启 microlib 时以下参与编译 */
#if !defined(__MICROLIB)
    #pragma import(__use_no_semihosting)
    struct __FILE { int handle; };
    FILE __stdout;
    FILE __stdin;
    void _sys_exit(int x) { (void)x; while (1); }
    void _ttywrch(int ch) { uart_send_byte(g_printf_port, (uint8_t)ch); }
#endif

/* 指定串口发送一字节 */
void uart_send_byte(UART_HandleTypeDef * port, uint8_t ch)
{
    if (port == NULL) return;
#if defined(HAL_UART_MODULE_ENABLED)
    if (port == TJC_UART_PORT)
        (void)tjc_uart_tx_enqueue(&ch, 1U);
    else
        HAL_UART_Transmit(port, &ch, 1, HAL_MAX_DELAY);
#else
    while (!(port->SR & USART_SR_TXE));         // 等待发送数据寄存器空
    port->DR = (ch & 0xFF);
    while (!(port->SR & USART_SR_TC));          // 等待发送完成
#endif
}

int fputc(int ch, FILE *f)                      // printf 数据重定向（默认串口）
{
    (void)f;
    uart_send_byte(g_printf_port, (uint8_t)ch);
    return ch;
}

#endif

/* 指定串口的 printf，不影响全局 printf 绑定 */
int uprintf(UART_HandleTypeDef * port, const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    int len = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    if (len > 0)
    {
        if (len > (int)sizeof(buf) - 1)
            len = (int)sizeof(buf) - 1;
        if (port == TJC_UART_PORT)
        {
            (void)tjc_uart_tx_enqueue((const uint8_t *)buf, (uint16_t)len);
        }
        else
        {
            for (int i = 0; i < len; i++)
            {
                uart_send_byte(port, (uint8_t)buf[i]);
            }
        }
    }
    return len;
}

/* —— 串口屏代码 —— */
#define TJC_FLOAT_SCALE 100.0f

volatile uint8_t TJC_Rx_DMA_Buf[TJC_RX_DMA_BUF_SIZE];       // 串口屏接收 DMA 缓冲区
static const uint8_t TJC_TAIL[3] = {0xFF, 0xFF, 0xFF};      // 发送数据固定帧尾
char TJC_Rx_RingBuf[TJC_RX_RING_BUF_SIZE] BACKUP_SRAM_DATA;  // 串口屏接收环形缓冲区
volatile uint16_t TJC_Rx_Len;                               // 串口屏接收环形缓冲区已缓存长度
static volatile uint16_t TJC_Rx_Head;                       // 串口屏接收环形缓冲区头索引
static volatile uint16_t TJC_Rx_Tail;                       // 串口屏接收环形缓冲区尾索引

enum
{
    TJC_DISPLAY_WAVEFORM_1_PERIOD_POINTS = 576U,
    TJC_DISPLAY_WAVEFORM_3_PERIOD_POINTS = 768U,
    TJC_DISPLAY_MAG_SPEC_POINTS = 768U,
    TJC_DISPLAY_MAG_SPEC_EDGE_MARGIN_POINTS = 24U,
    TJC_DISPLAY_POINT_CAPACITY = 768U,
    TJC_DISPLAY_TX_BUFFER_SIZE = 11000U,
    TJC_TX_DMA_QUEUE_SIZE = 16384U,
    TJC_DISPLAY_MODE_WAVEFORM = 1U,
    TJC_DISPLAY_MODE_MAG_SPEC = 2U,
    TJC_DISPLAY_WAVEFORM_COMPONENT_ID = 1U,
    TJC_DISPLAY_MAG_SPEC_COMPONENT_ID = 6U,
    TJC_DISPLAY_CHANGE_CONFIRM_COUNT = 3U,
    TJC_DISPLAY_COMPONENT_ROW_COUNT = 5U
};

enum
{
    TJC_RX_COMMAND_NONE = 0U,
    TJC_RX_COMMAND_W1,
    TJC_RX_COMMAND_W3,
    TJC_RX_COMMAND_VAL,
    TJC_RX_COMMAND_COMP,
    TJC_RX_COMMAND_SPEC,
    TJC_RX_COMMAND_IDLE,
    TJC_RX_COMMAND_RETRY,
    TJC_RX_COMMAND_CG,
    TJC_RX_COMMAND_KGR
};

enum
{
    TJC_DISPLAY_PAGE_NONE = 0U,
    TJC_DISPLAY_PAGE_WAVE1,
    TJC_DISPLAY_PAGE_WAVE3,
    TJC_DISPLAY_PAGE_VALUE,
    TJC_DISPLAY_PAGE_SPEC,
    TJC_DISPLAY_PAGE_COMP
};

static uint8_t  TJC_Display_CurrentFrame[TJC_DISPLAY_POINT_CAPACITY];
static uint8_t  TJC_Display_LastFrame[TJC_DISPLAY_POINT_CAPACITY];
static uint8_t  TJC_Display_TxBuffer[TJC_DISPLAY_TX_BUFFER_SIZE];
static uint8_t  TJC_Display_LastMode;
static uint8_t  TJC_Display_LastPeriodCount;
static uint8_t  TJC_Display_ChangeCount;
static uint8_t  TJC_Display_ActivePage;
static bool     TJC_Display_PageRefreshPending;
static bool     TJC_Display_HasLastFrame;
static uint16_t TJC_Display_LastPointCount;
static uint64_t TJC_Display_LastHarmonicSignature;
static float32_t TJC_Display_LastFundamentalFreqHz;
static float32_t TJC_Display_LastPeakToPeakMv;
static float32_t TJC_Display_LastTrueRmsMv;
static float32_t TJC_Display_LastHarmonicMagMv[FFT_HARMONIC_ORDER_MAX + 1U];
static uint8_t TJC_Tx_DMA_Queue[TJC_TX_DMA_QUEUE_SIZE];
static volatile uint16_t TJC_Tx_DMA_Head;
static volatile uint16_t TJC_Tx_DMA_Tail;
static volatile uint16_t TJC_Tx_DMA_Length;
static volatile bool TJC_Tx_DMA_Active;

static void tjc_send_measurement_values(void);
static void tjc_send_component_values(void);

static void tjc_uart_tx_start(void)
{
    uint16_t head;
    uint16_t tail;
    uint16_t length;

    if (TJC_Tx_DMA_Active || (TJC_UART_PORT->hdmatx == NULL)) return;
    head = TJC_Tx_DMA_Head;
    tail = TJC_Tx_DMA_Tail;
    if (head == tail) return;

    length = (head > tail) ?
             (uint16_t)(head - tail) :
             (uint16_t)(TJC_TX_DMA_QUEUE_SIZE - tail);
    TJC_Tx_DMA_Length = length;
    TJC_Tx_DMA_Active = true;
    if (HAL_UART_Transmit_DMA(TJC_UART_PORT,
                              &TJC_Tx_DMA_Queue[tail],
                              length) != HAL_OK)
    {
        TJC_Tx_DMA_Active = false;
        TJC_Tx_DMA_Length = 0U;
    }
}

static void tjc_uart_tx_reset(void)
{
    uint32_t primask = __get_PRIMASK();

    __disable_irq();
    TJC_Tx_DMA_Head = 0U;
    TJC_Tx_DMA_Tail = 0U;
    TJC_Tx_DMA_Length = 0U;
    TJC_Tx_DMA_Active = false;
    if (primask == 0U) __enable_irq();
}

static bool tjc_uart_tx_enqueue_parts(const uint8_t *first_data,
                                      uint16_t first_length,
                                      const uint8_t *second_data,
                                      uint16_t second_length)
{
    uint16_t head;
    uint16_t tail;
    uint16_t used;
    uint16_t free_length;
    uint16_t write_index;
    uint16_t copy_length;
    uint32_t total_length;
    uint32_t primask;

    if (((first_data == NULL) && (first_length > 0U)) ||
        ((second_data == NULL) && (second_length > 0U)))
    {
        return false;
    }
    total_length = (uint32_t)first_length + (uint32_t)second_length;
    if ((total_length == 0U) || (total_length >= TJC_TX_DMA_QUEUE_SIZE))
        return false;

    head = TJC_Tx_DMA_Head;
    tail = TJC_Tx_DMA_Tail;
    used = (head >= tail) ?
           (uint16_t)(head - tail) :
           (uint16_t)(TJC_TX_DMA_QUEUE_SIZE - tail + head);
    free_length = (uint16_t)(TJC_TX_DMA_QUEUE_SIZE - used - 1U);
    if (total_length > free_length) return false;

    write_index = head;
    if (first_length > 0U)
    {
        copy_length = (uint16_t)(TJC_TX_DMA_QUEUE_SIZE - write_index);
        if (copy_length > first_length) copy_length = first_length;
        memcpy(&TJC_Tx_DMA_Queue[write_index], first_data, copy_length);
        if (first_length > copy_length)
        {
            memcpy(TJC_Tx_DMA_Queue,
                   &first_data[copy_length],
                   (uint16_t)(first_length - copy_length));
        }
        write_index = (uint16_t)((write_index + first_length) %
                                 TJC_TX_DMA_QUEUE_SIZE);
    }
    if (second_length > 0U)
    {
        copy_length = (uint16_t)(TJC_TX_DMA_QUEUE_SIZE - write_index);
        if (copy_length > second_length) copy_length = second_length;
        memcpy(&TJC_Tx_DMA_Queue[write_index], second_data, copy_length);
        if (second_length > copy_length)
        {
            memcpy(TJC_Tx_DMA_Queue,
                   &second_data[copy_length],
                   (uint16_t)(second_length - copy_length));
        }
        write_index = (uint16_t)((write_index + second_length) %
                                 TJC_TX_DMA_QUEUE_SIZE);
    }

    primask = __get_PRIMASK();
    __disable_irq();
    TJC_Tx_DMA_Head = write_index;
    tjc_uart_tx_start();
    if (primask == 0U) __enable_irq();
    return true;
}

static bool tjc_uart_tx_enqueue(const uint8_t *data, uint16_t length)
{
    return tjc_uart_tx_enqueue_parts(data, length, NULL, 0U);
}

/* 指定串口发送多字节 */
static void uart_send_bytes(UART_HandleTypeDef * port, const uint8_t *buf, uint16_t len)
{
    if ((port == NULL) || (buf == NULL) || (len == 0U)) return;
    if (port == TJC_UART_PORT)
        (void)tjc_uart_tx_enqueue(buf, len);
    else
        HAL_UART_Transmit(port, (uint8_t *)buf, len, HAL_MAX_DELAY);
}

/* 串口屏发送命令并追加帧尾 */
static void tjc_send_bytes_with_tail(const uint8_t *buf, uint16_t len)
{
    (void)tjc_uart_tx_enqueue_parts(buf, len, TJC_TAIL, 3U);
}

static bool tjc_display_append_command(uint16_t *offset,
                                       const char *format, ...)
{
    uint16_t remaining;
    int length;
    va_list arguments;

    if ((offset == NULL) || (format == NULL) ||
        (*offset >= TJC_DISPLAY_TX_BUFFER_SIZE - 3U))
    {
        return false;
    }

    remaining = TJC_DISPLAY_TX_BUFFER_SIZE - *offset;
    va_start(arguments, format);
    length = vsnprintf((char *)&TJC_Display_TxBuffer[*offset],
                       remaining - 3U,
                       format,
                       arguments);
    va_end(arguments);
    if ((length <= 0) || (length >= (int)(remaining - 3U)))
        return false;

    *offset += (uint16_t)length;
    TJC_Display_TxBuffer[(*offset)++] = 0xFFU;
    TJC_Display_TxBuffer[(*offset)++] = 0xFFU;
    TJC_Display_TxBuffer[(*offset)++] = 0xFFU;
    return true;
}

static bool tjc_display_build_time_waveform(uint8_t period_count,
                                            uint16_t point_count)
{
    float32_t maximum_deviation = 0.0f;
    uint16_t point;

    for (point = 0U; point < FFT_SIGNAL_RECONSTRUCTION_POINTS; point++)
    {
        float32_t deviation = FFT_ReconstructedWave_Buf[point];

        if (deviation < 0.0f) deviation = -deviation;
        if (deviation > maximum_deviation) maximum_deviation = deviation;
    }
    if (maximum_deviation < 0.001f) return false;

    for (point = 0U; point < point_count; point++)
    {
        float32_t position =
            (float32_t)point * (float32_t)period_count *
            (float32_t)FFT_SIGNAL_RECONSTRUCTION_POINTS /
            (float32_t)(point_count - 1U);
        uint32_t base_index = (uint32_t)position;
        uint16_t index =
            (uint16_t)(base_index % FFT_SIGNAL_RECONSTRUCTION_POINTS);
        uint16_t next_index =
            (uint16_t)((index + 1U) % FFT_SIGNAL_RECONSTRUCTION_POINTS);
        float32_t fraction = position - (float32_t)base_index;
        float32_t sample = FFT_ReconstructedWave_Buf[index] +
            (FFT_ReconstructedWave_Buf[next_index] -
             FFT_ReconstructedWave_Buf[index]) * fraction;
        float32_t display_value = 127.5f +
            sample * 120.0f / maximum_deviation;

        if (display_value < 0.0f) display_value = 0.0f;
        if (display_value > 255.0f) display_value = 255.0f;
        TJC_Display_CurrentFrame[point] =
            (uint8_t)(display_value + 0.5f);
    }

    return true;
}

static bool tjc_display_build_magnitude_spectrum(const fft_result_t *result,
                                                 uint16_t point_count)
{
    float32_t maximum_magnitude = 0.0f;
    uint16_t highest_harmonic_order = 0U;
    uint16_t display_order_capacity;
    uint16_t plot_point_count;
    uint16_t peak;

    if ((result == NULL) || (result->peak_count == 0U))
    {
        return false;
    }

    if (point_count <= 2U * TJC_DISPLAY_MAG_SPEC_EDGE_MARGIN_POINTS)
        return false;
    for (peak = 0U; peak < result->peak_count; peak++)
    {
        uint16_t harmonic_order =
            result->every_peak_harmonic_order[peak];

        if ((harmonic_order == 0U) ||
            (harmonic_order > FFT_HARMONIC_ORDER_MAX))
        {
            continue;
        }
        if (harmonic_order > highest_harmonic_order)
            highest_harmonic_order = harmonic_order;
        if (result->every_peak_mag_mv[peak] > maximum_magnitude)
            maximum_magnitude = result->every_peak_mag_mv[peak];
    }
    if ((highest_harmonic_order == 0U) ||
        (maximum_magnitude < 0.001f))
    {
        return false;
    }

    if (highest_harmonic_order <= 16U)
        display_order_capacity = 16U;
    else if (highest_harmonic_order <= 24U)
        display_order_capacity = 24U;
    else if (highest_harmonic_order <= 32U)
        display_order_capacity = 32U;
    else if (highest_harmonic_order <= 40U)
        display_order_capacity = 40U;
    else if (highest_harmonic_order <= 48U)
        display_order_capacity = 48U;
    else
        display_order_capacity = FFT_HARMONIC_ORDER_MAX;

    memset(TJC_Display_CurrentFrame, 0, point_count);
    plot_point_count = point_count -
        2U * TJC_DISPLAY_MAG_SPEC_EDGE_MARGIN_POINTS;
    for (peak = 0U; peak < result->peak_count; peak++)
    {
        uint16_t harmonic_order =
            result->every_peak_harmonic_order[peak];
        uint16_t point;
        float32_t display_value;

        if ((harmonic_order == 0U) ||
            (harmonic_order > display_order_capacity))
        {
            continue;
        }
        point = TJC_DISPLAY_MAG_SPEC_EDGE_MARGIN_POINTS +
            (uint16_t)(((uint32_t)(2U * harmonic_order - 1U) *
                        plot_point_count) /
                       (2U * display_order_capacity));
        display_value = result->every_peak_mag_mv[peak] *
                        250.0f / maximum_magnitude;
        if (display_value > 255.0f) display_value = 255.0f;
        if (point < point_count)
            TJC_Display_CurrentFrame[point] =
                (uint8_t)(display_value + 0.5f);
    }

    return true;
}

static uint64_t tjc_display_get_harmonic_signature(const fft_result_t *result)
{
    uint64_t signature = 0U;
    uint16_t peak;

    if (result == NULL) return 0U;
    for (peak = 0U; peak < result->peak_count; peak++)
    {
        uint16_t order = result->every_peak_harmonic_order[peak];

        if ((order > 0U) && (order < 64U))
            signature |= ((uint64_t)1U << order);
    }
    return signature;
}

static bool tjc_display_value_is_similar(float32_t current,
                                         float32_t previous,
                                         float32_t minimum_tolerance,
                                         float32_t relative_tolerance)
{
    float32_t difference = current - previous;
    float32_t reference = current;
    float32_t tolerance;

    if (difference < 0.0f) difference = -difference;
    if (reference < 0.0f) reference = -reference;
    if (previous < 0.0f) previous = -previous;
    if (previous > reference) reference = previous;
    tolerance = reference * relative_tolerance;
    if (tolerance < minimum_tolerance) tolerance = minimum_tolerance;
    return difference <= tolerance;
}

static bool tjc_display_measurement_is_similar(const fft_result_t *result)
{
    uint16_t peak;

    if (result == NULL) return false;
    if (!tjc_display_value_is_similar(result->fundamental_freq_hz,
                                      TJC_Display_LastFundamentalFreqHz,
                                      500.0f, 0.0f))
    {
        return false;
    }
    if (!tjc_display_value_is_similar(result->peak_to_peak_mv,
                                      TJC_Display_LastPeakToPeakMv,
                                      2.0f, 0.02f))
    {
        return false;
    }
    if (!tjc_display_value_is_similar(result->true_rms_mv,
                                      TJC_Display_LastTrueRmsMv,
                                      2.0f, 0.02f))
    {
        return false;
    }

    for (peak = 0U; peak < result->peak_count; peak++)
    {
        uint16_t order = result->every_peak_harmonic_order[peak];

        if ((order == 0U) || (order > FFT_HARMONIC_ORDER_MAX))
            continue;
        if (!tjc_display_value_is_similar(
                result->every_peak_mag_mv[peak],
                TJC_Display_LastHarmonicMagMv[order],
                2.0f, 0.05f))
        {
            return false;
        }
    }

    return true;
}

static void tjc_display_save_measurement(const fft_result_t *result)
{
    uint16_t peak;

    if (result == NULL) return;
    TJC_Display_LastFundamentalFreqHz = result->fundamental_freq_hz;
    TJC_Display_LastPeakToPeakMv = result->peak_to_peak_mv;
    TJC_Display_LastTrueRmsMv = result->true_rms_mv;
    memset(TJC_Display_LastHarmonicMagMv, 0,
           sizeof(TJC_Display_LastHarmonicMagMv));

    for (peak = 0U; peak < result->peak_count; peak++)
    {
        uint16_t order = result->every_peak_harmonic_order[peak];

        if ((order > 0U) && (order <= FFT_HARMONIC_ORDER_MAX))
            TJC_Display_LastHarmonicMagMv[order] =
                result->every_peak_mag_mv[peak];
    }
}

static bool tjc_display_frame_is_similar(uint16_t point_count)
{
    uint32_t difference_sum = 0U;
    uint16_t large_difference_count = 0U;
    uint8_t maximum_difference = 0U;
    uint16_t point;

    for (point = 0U; point < point_count; point++)
    {
        uint8_t current = TJC_Display_CurrentFrame[point];
        uint8_t previous = TJC_Display_LastFrame[point];
        uint8_t difference = (current >= previous) ?
                             (current - previous) :
                             (previous - current);

        difference_sum += difference;
        if (difference > 8U) large_difference_count++;
        if (difference > maximum_difference)
            maximum_difference = difference;
    }

    return (difference_sum <= (uint32_t)point_count * 2U) &&
           (large_difference_count <= point_count / 20U) &&
           (maximum_difference <= 40U);
}

static bool tjc_display_should_refresh(uint8_t display_mode,
                                       uint8_t period_count,
                                       uint64_t harmonic_signature,
                                       const fft_result_t *result,
                                       uint16_t point_count)
{
    if (!TJC_Display_HasLastFrame ||
        (display_mode != TJC_Display_LastMode) ||
        (period_count != TJC_Display_LastPeriodCount) ||
        (point_count != TJC_Display_LastPointCount))
    {
        TJC_Display_ChangeCount = 0U;
        return true;
    }

    if ((harmonic_signature != TJC_Display_LastHarmonicSignature) ||
        !tjc_display_measurement_is_similar(result))
    {
        TJC_Display_ChangeCount = 0U;
        return true;
    }

    if (tjc_display_frame_is_similar(point_count))
    {
        TJC_Display_ChangeCount = 0U;
        return false;
    }

    if (TJC_Display_ChangeCount < TJC_DISPLAY_CHANGE_CONFIRM_COUNT)
        TJC_Display_ChangeCount++;
    if (TJC_Display_ChangeCount < TJC_DISPLAY_CHANGE_CONFIRM_COUNT)
        return false;

    TJC_Display_ChangeCount = 0U;
    return true;
}

static void tjc_display_refresh(uint8_t display_mode,
                                uint8_t component_id,
                                uint8_t period_count,
                                uint64_t harmonic_signature,
                                const fft_result_t *result,
                                uint16_t point_count)
{
    uint16_t tx_length = 0U;
    uint16_t point;

    if (!TJC_Display_HasLastFrame && (HAL_GetTick() < 800U)) return;
    if (!tjc_display_should_refresh(display_mode,
                                    period_count,
                                    harmonic_signature,
                                    result,
                                    point_count))
    {
        return;
    }

    if (!tjc_display_append_command(&tx_length,
                                    "cle %u,0",
                                    (unsigned int)component_id)) return;
    for (point = 0U; point < point_count; point++)
    {
        if (!tjc_display_append_command(
                &tx_length,
                "add %u,0,%u",
                (unsigned int)component_id,
                (unsigned int)TJC_Display_CurrentFrame[point]))
        {
            return;
        }
    }
    if (!tjc_uart_tx_enqueue(TJC_Display_TxBuffer, tx_length)) return;

    memcpy(TJC_Display_LastFrame,
           TJC_Display_CurrentFrame,
           sizeof(TJC_Display_LastFrame));
    TJC_Display_LastMode = display_mode;
    TJC_Display_LastPeriodCount = period_count;
    TJC_Display_LastPointCount = point_count;
    TJC_Display_LastHarmonicSignature = harmonic_signature;
    tjc_display_save_measurement(result);
    TJC_Display_HasLastFrame = true;
}

void TJC_Display_WaveForm(uint8_t period_count)
{
    uint64_t harmonic_signature;
    uint16_t point_count;

    if ((period_count != 1U) && (period_count != 3U)) return;
    if (!FFT_SpecAnalyzer_Result.valid) return;
    point_count = (period_count == 1U) ?
                  TJC_DISPLAY_WAVEFORM_1_PERIOD_POINTS :
                  TJC_DISPLAY_WAVEFORM_3_PERIOD_POINTS;
    if (!tjc_display_build_time_waveform(period_count, point_count))
        return;

    harmonic_signature =
        tjc_display_get_harmonic_signature(&FFT_SpecAnalyzer_Result);
    tjc_display_refresh(TJC_DISPLAY_MODE_WAVEFORM,
                        TJC_DISPLAY_WAVEFORM_COMPONENT_ID,
                        period_count,
                        harmonic_signature,
                        &FFT_SpecAnalyzer_Result,
                        point_count);
}

void TJC_Display_MagSpec(uint8_t period_count)
{
    uint64_t harmonic_signature;

    if ((period_count != 1U) && (period_count != 3U)) return;
    if (!FFT_SpecAnalyzer_Result.valid) return;
    if (!tjc_display_build_magnitude_spectrum(
            &FFT_SpecAnalyzer_Result,
            TJC_DISPLAY_MAG_SPEC_POINTS))
    {
        return;
    }

    harmonic_signature =
        tjc_display_get_harmonic_signature(&FFT_SpecAnalyzer_Result);
    tjc_display_refresh(TJC_DISPLAY_MODE_MAG_SPEC,
                        TJC_DISPLAY_MAG_SPEC_COMPONENT_ID,
                        period_count,
                        harmonic_signature,
                        &FFT_SpecAnalyzer_Result,
                        TJC_DISPLAY_MAG_SPEC_POINTS);
}

static void tjc_display_force_refresh(void)
{
    TJC_Display_HasLastFrame = false;
    TJC_Display_ChangeCount = 0U;
}

static void tjc_display_abort_transmit(void)
{
    if (UART_SCREEN->gState == HAL_UART_STATE_READY) return;
    if (HAL_UART_AbortTransmit(UART_SCREEN) == HAL_OK)
    {
        tjc_uart_tx_reset();
        uart_send_bytes(UART_SCREEN, TJC_TAIL, 3U);
    }
}

void TJC_Display_Process(bool component_phase_ready)
{
    bool force_refresh;

    if (TJC_Display_ActivePage == TJC_DISPLAY_PAGE_NONE)
    {
        if (TJC_Display_PageRefreshPending)
        {
            TJC_Display_PageRefreshPending = false;
            tjc_display_force_refresh();
        }
        return;
    }
    if (!TJC_Display_PageRefreshPending) return;
    if (!FFT_SpecAnalyzer_Result.valid) return;
    /* 分量页保留刷新请求，直到当前相位窗口发布。 */
    if (TJC_Display_ActivePage == TJC_DISPLAY_PAGE_COMP && !component_phase_ready) return;
    force_refresh = TJC_Display_PageRefreshPending;
    if (force_refresh)
    {
        TJC_Display_PageRefreshPending = false;
        tjc_display_force_refresh();
    }

    if (TJC_Display_ActivePage == TJC_DISPLAY_PAGE_WAVE1)
    {
        if (force_refresh) tjc_send_measurement_values();
        TJC_Display_WaveForm(1U);
    }
    else if (TJC_Display_ActivePage == TJC_DISPLAY_PAGE_WAVE3)
    {
        TJC_Display_WaveForm(3U);
    }
    else if (TJC_Display_ActivePage == TJC_DISPLAY_PAGE_VALUE)
    {
        if (force_refresh) tjc_send_measurement_values();
    }
    else if (TJC_Display_ActivePage == TJC_DISPLAY_PAGE_SPEC)
    {
        TJC_Display_MagSpec(3U);
    }
    else if (TJC_Display_ActivePage == TJC_DISPLAY_PAGE_COMP)
    {
        if (force_refresh) tjc_send_component_values();
    }
}

/* 清空串口屏接收环形缓冲区 */
static void tjc_rx_ring_clear(void)
{
    TJC_Rx_Head = 0;
    TJC_Rx_Tail = 0;
    TJC_Rx_Len = 0;
}

/* 写入一字节到串口屏接收环形缓冲区 */
static void tjc_rx_ring_write(uint8_t data)
{
    if (TJC_Rx_Len >= TJC_RX_RING_BUF_SIZE)
    {
        return;                                             // 满了丢弃
    }

    TJC_Rx_RingBuf[TJC_Rx_Tail] = (char)data;
    TJC_Rx_Tail = (TJC_Rx_Tail + 1U) % TJC_RX_RING_BUF_SIZE;
    TJC_Rx_Len++;
}

/* 发送任意字符串命令 */
void tjc_send_cmd(const char *str)
{
    if (str == NULL) return;
    tjc_send_bytes_with_tail((const uint8_t *)str, (uint16_t)strlen(str));
}

/* 发送文本(文本控件名称,文本内容) */
void tjc_send_txt(const char *objname, const char *text)
{
    char buf[512];
    int n;

    if ((objname == NULL) || (text == NULL)) return;

    n = snprintf(buf, sizeof(buf), "%s.txt=\"%s\"", objname, text);
    if (n > 0)
    {
        if (n > (int)sizeof(buf) - 1) n = sizeof(buf) - 1;
        tjc_send_bytes_with_tail((const uint8_t *)buf, (uint16_t)n);
    }
}

/* 发送整数(数值控件名称,整数内容) */
void tjc_send_int(const char *objname, int val)
{
    char buf[64];
    int n = snprintf(buf, sizeof(buf), "%s.val=%d", objname, val);
    if (n > 0)
    {
        if (n > (int)sizeof(buf) - 1) n = sizeof(buf) - 1;
        tjc_send_bytes_with_tail((const uint8_t *)buf, (uint16_t)n);
    }
}

/* 发送浮点数(数值控件名称,浮点数内容) 固定保留两位小数 */
void tjc_send_float(const char *objname, float val, uint8_t dp)
{
    tjc_send_int(objname, (int)roundf(val * pow(10, dp)));
}

/* 设置可见性(控件名称,显示状态) */
void tjc_set_visible(const char *objname, uint8_t visible)
{
    if (objname == NULL) return;
    char buf[48];
    int n = snprintf(buf, sizeof(buf), "vis %s,%u", objname, visible ? 1 : 0);
    if (n > 0)
    {
        if (n > (int)sizeof(buf) - 1) n = sizeof(buf) - 1;
        tjc_send_bytes_with_tail((const uint8_t *)buf, (uint16_t)n);
    }
}

/* 启动串口 IDLE + DMA 接收 */
static void tjc_uart_start_receive(void)
{
    if (TJC_UART_PORT->hdmarx == NULL) return;
    if (HAL_UARTEx_ReceiveToIdle_DMA(TJC_UART_PORT,
                                     (uint8_t *)TJC_Rx_DMA_Buf,
                                     TJC_RX_DMA_BUF_SIZE) == HAL_OK)
    {
        __HAL_DMA_DISABLE_IT(TJC_UART_PORT->hdmarx, DMA_IT_HT);       // 关闭DMA半传输中断
    }
}

/* 串口屏初始化 */
void TJC_Init(void)
{
    if ((TJC_UART_PORT->hdmarx == NULL) ||
        (TJC_UART_PORT->hdmatx == NULL))
    {
        Error_Handler();
    }
    tjc_uart_tx_reset();
    tjc_rx_ring_clear();
    TJC_Display_ActivePage = TJC_DISPLAY_PAGE_NONE;
    TJC_Display_PageRefreshPending = false;
    tjc_display_force_refresh();
    tjc_uart_start_receive();
}

static bool tjc_rx_history_ends_with(const char *history,
                                     uint8_t history_length,
                                     const char *token,
                                     uint8_t token_length)
{
    if ((history == NULL) || (token == NULL) ||
        (history_length < token_length))
    {
        return false;
    }
    return memcmp(&history[history_length - token_length],
                  token,
                  token_length) == 0;
}

static void tjc_send_measurement_values(void)
{
    if (!FFT_SpecAnalyzer_Result.valid) return;

    tjc_send_cmd("x_upp.vvs1=3");
    tjc_send_cmd("x_rms.vvs1=3");
    tjc_send_cmd("x_f1.vvs1=3");
    tjc_send_float("x_upp",
                   FFT_SpecAnalyzer_Result.peak_to_peak_mv,
                   3U);
    tjc_send_float("x_rms",
                   FFT_SpecAnalyzer_Result.true_rms_mv,
                   3U);
    tjc_send_float("x_f1",
                   FFT_SpecAnalyzer_Result.fundamental_freq_hz /
                   1000.0f,
                   3U);
}

static void tjc_send_component_values(void)
{
    char tag_control[16];
    char frequency_control[16];
    char amplitude_control[16];
    char phase_control[16];
    char tag_text[8];
    char command[24];
    uint16_t selected_peak[TJC_DISPLAY_COMPONENT_ROW_COUNT];
    uint16_t harmonic_order;
    uint16_t row;
    uint16_t peak;
    uint16_t next_row = 1U;

    if (!FFT_SpecAnalyzer_Result.valid) return;

    for (row = 0U; row < TJC_DISPLAY_COMPONENT_ROW_COUNT; row++)
        selected_peak[row] = FFT_SpecAnalyzer_Result.peak_count;

    for (peak = 0U; peak < FFT_SpecAnalyzer_Result.peak_count; peak++)
    {
        if (FFT_SpecAnalyzer_Result.every_peak_harmonic_order[peak] == 1U)
        {
            selected_peak[0] = peak;
            break;
        }
    }

    for (harmonic_order = 2U;
         harmonic_order <= FFT_HARMONIC_ORDER_MAX &&
         next_row < TJC_DISPLAY_COMPONENT_ROW_COUNT;
         harmonic_order++)
    {
        for (peak = 0U; peak < FFT_SpecAnalyzer_Result.peak_count; peak++)
        {
            if (FFT_SpecAnalyzer_Result.every_peak_harmonic_order[peak] ==
                harmonic_order)
            {
                selected_peak[next_row++] = peak;
                break;
            }
        }
    }

    for (row = 0U; row < TJC_DISPLAY_COMPONENT_ROW_COUNT; row++)
    {
        float32_t frequency_khz = 0.0f;
        float32_t amplitude_mv = 0.0f;
        float32_t phase_deg = 0.0f;

        (void)snprintf(tag_control, sizeof(tag_control),
                       "t_tag%u", (unsigned int)row);
        (void)snprintf(frequency_control, sizeof(frequency_control),
                       "x_freq%u", (unsigned int)row);
        (void)snprintf(amplitude_control, sizeof(amplitude_control),
                       "x_amp%u", (unsigned int)row);
        (void)snprintf(phase_control, sizeof(phase_control),
                       "x_phase%u", (unsigned int)row);

        peak = selected_peak[row];
        if (peak < FFT_SpecAnalyzer_Result.peak_count)
        {
            harmonic_order =
                FFT_SpecAnalyzer_Result.every_peak_harmonic_order[peak];
            frequency_khz =
                FFT_SpecAnalyzer_Result.every_peak_freq_point[peak] *
                FFT_SpecAnalyzer_Result.resolution_hz / 1000.0f;
            amplitude_mv =
                FFT_SpecAnalyzer_Result.every_peak_mag_mv[peak];
            phase_deg =
                FFT_SpecAnalyzer_Result.every_peak_phase_deg[peak];
            if (phase_deg >= 359.995f) phase_deg = 0.0f;
            (void)snprintf(tag_text, sizeof(tag_text),
                           "H%u", (unsigned int)harmonic_order);
        }
        else
        {
            tag_text[0] = '\0';
        }

        tjc_send_txt(tag_control, tag_text);
        (void)snprintf(command, sizeof(command),
                       "%s.vvs1=3", frequency_control);
        tjc_send_cmd(command);
        (void)snprintf(command, sizeof(command),
                       "%s.vvs1=3", amplitude_control);
        tjc_send_cmd(command);
        (void)snprintf(command, sizeof(command),
                       "%s.vvs1=2", phase_control);
        tjc_send_cmd(command);
        tjc_send_float(frequency_control, frequency_khz, 3U);
        tjc_send_float(amplitude_control, amplitude_mv, 3U);
        tjc_send_float(phase_control, phase_deg, 2U);
    }
}

static bool tjc_rx_apply_command(uint8_t command)
{
    if (command == TJC_RX_COMMAND_W1)
        TJC_Display_ActivePage = TJC_DISPLAY_PAGE_WAVE1;
    else if (command == TJC_RX_COMMAND_W3)
        TJC_Display_ActivePage = TJC_DISPLAY_PAGE_WAVE3;
    else if (command == TJC_RX_COMMAND_VAL)
        TJC_Display_ActivePage = TJC_DISPLAY_PAGE_VALUE;
    else if (command == TJC_RX_COMMAND_COMP)
        TJC_Display_ActivePage = TJC_DISPLAY_PAGE_COMP;
    else if (command == TJC_RX_COMMAND_SPEC)
        TJC_Display_ActivePage = TJC_DISPLAY_PAGE_SPEC;
    else if (command == TJC_RX_COMMAND_IDLE)
        TJC_Display_ActivePage = TJC_DISPLAY_PAGE_NONE;
    else if (command == TJC_RX_COMMAND_RETRY)
    {
        if (TJC_Display_ActivePage == TJC_DISPLAY_PAGE_NONE)
            return false;
    }
    else if (command == TJC_RX_COMMAND_CG)
        MeasurementMode_Set(MEASUREMENT_MODE_CONVENTIONAL);
    else if (command == TJC_RX_COMMAND_KGR)
        MeasurementMode_Set(MEASUREMENT_MODE_ANTI_INTERFERENCE);
    else
        return false;

    TJC_Display_PageRefreshPending = true;
    return true;
}

/* 处理串口接收数据 */
void TJC_Rx_Process(void)
{
    char data[TJC_RX_DMA_BUF_SIZE + 1U];
    static char command_history[5];
    static uint8_t command_history_length;
    uint8_t command = TJC_RX_COMMAND_NONE;
    bool display_request = false;
    uint16_t index;
    uint16_t len;
    uint32_t primask;

    if (TJC_Rx_Len == 0U) return;

    /* 关中断并从环形缓冲区按字节取出一段数据 */
    primask = __get_PRIMASK();
    __disable_irq();

    len = 0;
    while ((TJC_Rx_Len > 0U) && (len < TJC_RX_DMA_BUF_SIZE))
    {
        data[len++] = TJC_Rx_RingBuf[TJC_Rx_Head];
        TJC_Rx_Head = (TJC_Rx_Head + 1U) % TJC_RX_RING_BUF_SIZE;
        TJC_Rx_Len--;
    }
    data[len] = '\0';

    if (primask == 0U) __enable_irq();

    for (index = 0U; index < len; index++)
    {
        char current = data[index];

        if (!(((current >= 'a') && (current <= 'z')) ||
              ((current >= '0') && (current <= '9'))))
        {
            command_history_length = 0U;
            continue;
        }

        if (command_history_length < sizeof(command_history))
        {
            command_history[command_history_length++] = current;
        }
        else
        {
            memmove(command_history,
                    &command_history[1],
                    sizeof(command_history) - 1U);
            command_history[sizeof(command_history) - 1U] = current;
        }

        if (tjc_rx_history_ends_with(command_history,
                                     command_history_length,
                                     "w1", 2U))
            command = TJC_RX_COMMAND_W1;
        else if (tjc_rx_history_ends_with(command_history,
                                          command_history_length,
                                          "w3", 2U))
            command = TJC_RX_COMMAND_W3;
        else if (tjc_rx_history_ends_with(command_history,
                                          command_history_length,
                                          "val", 3U))
            command = TJC_RX_COMMAND_VAL;
        else if (tjc_rx_history_ends_with(command_history,
                                          command_history_length,
                                          "comp", 4U))
            command = TJC_RX_COMMAND_COMP;
        else if (tjc_rx_history_ends_with(command_history,
                                          command_history_length,
                                          "spec", 4U))
            command = TJC_RX_COMMAND_SPEC;
        else if (tjc_rx_history_ends_with(command_history,
                                          command_history_length,
                                          "idle", 4U))
            command = TJC_RX_COMMAND_IDLE;
        else if (tjc_rx_history_ends_with(command_history,
                                          command_history_length,
                                          "retry", 5U))
            command = TJC_RX_COMMAND_RETRY;
        else if (tjc_rx_history_ends_with(command_history,
                                          command_history_length,
                                          "cg", 2U))
            command = TJC_RX_COMMAND_CG;
        else if (tjc_rx_history_ends_with(command_history,
                                          command_history_length,
                                          "kgr", 3U))
            command = TJC_RX_COMMAND_KGR;

        if (command != TJC_RX_COMMAND_NONE)
        {
            if (tjc_rx_apply_command(command))
                display_request = true;
            command_history_length = 0U;
            command = TJC_RX_COMMAND_NONE;
        }
    }

    if (display_request)
    {
        tjc_display_abort_transmit();
    }
}

/* 串口 IDLE/DMA 接收完成回调函数(Size = 本次实际收到的字节数) */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
    if (huart->Instance == TJC_UART_INS)
    {
        if (Size > TJC_RX_DMA_BUF_SIZE) Size = TJC_RX_DMA_BUF_SIZE;
        for (uint16_t i = 0; i < Size; i++)
        {
            tjc_rx_ring_write(TJC_Rx_DMA_Buf[i]);             // DMA 数据转运到环形缓冲区
        }
        tjc_uart_start_receive();
    }
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == TJC_UART_INS)
    {
        if (TJC_Tx_DMA_Active)
        {
            TJC_Tx_DMA_Tail =
                (uint16_t)((TJC_Tx_DMA_Tail + TJC_Tx_DMA_Length) %
                           TJC_TX_DMA_QUEUE_SIZE);
        }
        TJC_Tx_DMA_Length = 0U;
        TJC_Tx_DMA_Active = false;
        tjc_uart_tx_start();
    }
}

/* 出错回调函数（DMA 出错、ORE 溢出等），重启接收避免停摆 */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == TJC_UART_INS)
    {
        if (TJC_Tx_DMA_Active &&
            (huart->gState == HAL_UART_STATE_READY))
        {
            TJC_Tx_DMA_Length = 0U;
            TJC_Tx_DMA_Active = false;
            tjc_uart_tx_start();
        }
        tjc_uart_start_receive();
    }
}

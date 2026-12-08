#ifndef TJC_USART_HMI_H
#define TJC_USART_HMI_H

#include <stdbool.h>
#include <stdint.h>
#include <stdarg.h>
#include "usart.h"

#define TJC_UART     		huart6				// 串口屏所用串口
#define TJC_UART_INS 		USART6				// 串口屏实例
#define TJC_UART_PORT      (&TJC_UART)

/* —— 多路串口重定向代码 —— */
#if defined(HAL_UART_MODULE_ENABLED)     
    #define UART_ADCs       (&huart1)               // ADCs 发送数据串口
    #define UART_SCREEN     TJC_UART_PORT            // 串口屏
    #define UART_DEBUG      (&huart2)               // 调试串口
	
#else                                          
    #include "stm32f4xx.h"
    #define UART_ADCs       USART1
    #define UART_SCREEN     USART2
    #define UART_DEBUG      USART6           
#endif /* HAL_UART_MODULE_ENABLED */

extern UART_HandleTypeDef * g_printf_port;                  	    // 当前 printf 重定向串口

void uart_send_byte(UART_HandleTypeDef * port, uint8_t ch); 	    // 指定串口发送一字节
void printf_redirect(UART_HandleTypeDef * port);            	    // 运行时切换 printf 重定向串口
int  uprintf(UART_HandleTypeDef * port, const char *fmt, ...);	    // 指定串口输出，不影响全局 printf

/* —— 串口屏代码 —— */
#define TJC_RX_DMA_BUF_SIZE     128U  				                // 接收 DMA 缓冲区大小(Byte)
#define TJC_RX_RING_BUF_SIZE    512U                                // 接收环形缓冲区大小(Byte)

extern volatile uint8_t  TJC_Rx_DMA_Buf[TJC_RX_DMA_BUF_SIZE];       // 接收 DMA 缓冲区
extern char              TJC_Rx_RingBuf[TJC_RX_RING_BUF_SIZE];       // 接收环形缓冲区
extern volatile uint16_t TJC_Rx_Len;                                // 接收环形缓冲区已缓存长度

/* 发送 api ,所有 api 自动发送帧尾 */
void tjc_send_cmd   (const char *str);                              // 发送任意命令(命令字符串)
void tjc_send_txt   (const char *objname, const char *text);        // 发送文本(文本控件名称,文本内容)
void tjc_send_int   (const char *objname, int val);                 // 发送整数(数值控件名称,整数内容)
void tjc_send_float (const char *objname, float val, uint8_t dp);   // 发送浮点数(数值控件名称,浮点数内容)
void tjc_set_visible(const char *objname, uint8_t visible);         // 设置可见性(控件名称,显示状态)

void TJC_Init(void);                                                // 串口屏初始化并启动接收
void TJC_Rx_Process(void);                                          // 发送数据给串口屏的线程

void TJC_Display_WaveForm(uint8_t period_count);
void TJC_Display_MagSpec(uint8_t period_count);
void TJC_Display_Process(bool component_phase_ready);

#endif /* TJC_USART_HMI_H */

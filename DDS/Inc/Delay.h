/**********************************************************
* @ File name -> delay.h
* @ Version   -> V1.0.1
* @ Date      -> 02-26-2014
* @ Brief     -> 系统延时相关的函数头文件
 V1.0.1
* @ Revise    -> 增加另外一种延时计算方法
**********************************************************/

#ifndef DELAY_H
#define DELAY_H

/**********************************************************
                     外部函数头文件                        
**********************************************************/

#include "sys.h"
#include "main.h"

/********************************************************
延时函数计数来源定义(_USER_SysTick=1,使用系统定时器延时;_USER_SysTick=0,使用DWT计数器延时)
********************************************************/
#define _USER_SysTick					0	//使用系统定时器延时

/**********************************************************
                   定义其他延时计数资源
**********************************************************/

#if !_USER_SysTick						//使用DWT计数器延时

#define DWT_CTRL				*(volatile uint32_t*)0xe0001000	//DWT控制寄存器
#define DWT_CYCCNT			*(volatile uint32_t*)0xe0001004	//DWT当前PC采样周期计数寄存器
										
#define DWT_CPICNT			*(volatile uint32_t*)0xe0001008	//DWT当前CPI计数寄存器
#define DEM_CTRL				*(volatile uint32_t*)0xe000edfc	//调试异常和监控控制寄存器

#endif

/**********************************************************
                     外部功能函数
**********************************************************/

#if _USER_SysTick					//使用系统定时器延时

void delay_init(uint8_t SYSCLK);		//初始化延时函数
void delay_us(uint32_t nus);			//延时n个us
void delay_ms(uint16_t nms);			//延时n个ms

#else							//否则使用DWT计数器延时

void delay_init(uint8_t SYSCLK);		//初始化延时函数
void delay_us(uint32_t nus);			//延时n个us

/*延时ms级定义，延时范围：1 ~ 65535ms。延时最大值可变，不爆机uint32_t/1000范围即可*/
#define delay_ms(nms)			delay_us((uint16_t)nms*1000)

#endif

#endif /* DELAY_H */

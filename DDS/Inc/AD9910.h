/* 输出非正弦波的各点数的可调频率范围表
*32->	119.21~7.8125MHZ
*64->	59.61~3.906MHZ
*128->	29.80~1.953MHZ
*256->	14.9~976.56KHZ
*512->	7.45~488.28KHZ
*1024->	3.73~244.14KHZ
*/


#ifndef AD9910_H
#define AD9910_H

#include "main.h"
/*点数仅支持32、64、128、256、512、1024*/
#define Wave_Points 1024			//波形点数(仅对非正弦波有效, 最大点数不允许超过1024)
#define uchar 	unsigned char
#define uint  	unsigned int	
#define ulong 	unsigned long int
/***************************************************************
**以下的注释代表模块出厂时配置好的端口,没有注释代表沿用原配置的端口
**DDS需要用到的所有GPIO口统一在此修改,PAout(1)表示PA1,以此类推
***************************************************************/
#define AD9910_PWR		PBout(13)	//PC13
#define PF1				PBout(15)	//PC10
#define OSK				PDout(9)	//PC8
#define DRC				PDout(11)	//PA4
#define AD9910_SDIO		PDout(14)	//PA5
#define SCLK			PDout(13)	//PA2
#define CSB				PDout(15)	//PB10
#define RST				PBout(11)	//PA6
#define PF2				PEout(15)	//PC5
#define PF0				PEout(13)	//PC4
#define IOUP			PEout(11)	//PC3
#define DRO				PEout(9)	//PC2
#define DPH				PEout(7)	//PC1

/* AD99910 非正弦波形枚举 */
typedef enum 
{
	TRIG_WAVE = 0,	
	SQR_WAVE,
	SAWTOOTH_WAVE,
	SINC_WAVE
} AD9910_WaveTypedef;

/* AD9910 扫频模式枚举 */
typedef enum 
{
  AutoSweep = 0U,
  ManualSweep
} SweepFreqModeTypedef;

/* 模块初始化 */
void AD9910_Init(void);
/* 正弦波点频函数 */
void AD9910_Sine_Output(ulong Freq, uint16_t Amp);
/* 正弦波扫频函数 */
void AD9910_Sine_SweepFreq_Output(SweepFreqModeTypedef sweep_mode, uint32_t min_freq, uint32_t max_freq, 
						uint32_t up_sweep_step, uint32_t down_sweep_step, 
						uint16_t up_sweep_rate, uint16_t down_sweep_rate);
/* 非正弦波点频函数(仅支持输出方波、三角波、锯齿波、SINC波) */
void AD9910_RAM_WAVE_Output(AD9910_WaveTypedef wave, uint16_t wave_freq_div);

#endif /* AD9910_H */

#ifndef FFT_H
#define FFT_H

#include "main.h"
#include "ADCs.h"

#define FFT_CONVENTIONAL_AMPLITUDE_CAL_C0      (1.011674169f)
#define FFT_CONVENTIONAL_AMPLITUDE_CAL_C1      (0.099462250f)
#define FFT_CONVENTIONAL_AMPLITUDE_CAL_C2      (-0.213984717f)
#define FFT_CONVENTIONAL_AMPLITUDE_CAL_C3      (0.139314951f)
#define FFT_CONVENTIONAL_AMPLITUDE_CAL_A1      (-0.000839940f)
#define FFT_CONVENTIONAL_AMPLITUDE_CAL_A2      (-0.005377709f)
#define FFT_CONVENTIONAL_AMPLITUDE_FREQ_HZ     (500000.0f)
#define FFT_CONVENTIONAL_AMPLITUDE_REF_MV      (50.0f)
#define FFT_CONVENTIONAL_PHASE_CAL_C0           (-0.015675453f)
#define FFT_CONVENTIONAL_PHASE_CAL_C2           (-0.471197182f)
#define FFT_CONVENTIONAL_PHASE_CAL_C3           (0.523717292f)
#define FFT_CONVENTIONAL_PHASE_CAL_C4           (-0.602260299f)

// #define FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_C0  (0.996471837f)
// #define FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_C1  (0.131264260f)
// #define FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_C2  (-0.240053745f)
// #define FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_C3  (0.164437380f)
// #define FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_A1  (0.008919515f)
// #define FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_A2  (-0.003379871f)
// #define FFT_ANTI_INTERFERENCE_AMPLITUDE_FREQ_HZ (500000.0f)
// #define FFT_ANTI_INTERFERENCE_AMPLITUDE_REF_MV  (100.0f)

// #define FFT_ANTI_INTERFERENCE_VPP_CAL_C0        (1.028434073f)
// #define FFT_ANTI_INTERFERENCE_VPP_CAL_F1        (0.009508380f)
// #define FFT_ANTI_INTERFERENCE_VPP_CAL_F2        (-0.033031162f)
// #define FFT_ANTI_INTERFERENCE_VPP_CAL_R1        (0.010467808f)
// #define FFT_ANTI_INTERFERENCE_VPP_CAL_FR        (0.021168511f)
// #define FFT_ANTI_INTERFERENCE_VPP_CAL_R2        (-0.044576071f)
// #define FFT_ANTI_INTERFERENCE_VPP_FREQ_HZ       (250000.0f)

// #define FFT_ANTI_INTERFERENCE_VPP_ODD_CAL_C0    (0.010493558f)
// #define FFT_ANTI_INTERFERENCE_VPP_ODD_CAL_R1    (-0.039380419f)
// #define FFT_ANTI_INTERFERENCE_VPP_ODD_CAL_R2    (0.024670087f)
// #define FFT_ANTI_INTERFERENCE_VPP_ODD_FREQ_HZ   (166500.0f)
// #define FFT_ANTI_INTERFERENCE_VPP_THREE_CAL_C0  (0.984848075f)
// #define FFT_ANTI_INTERFERENCE_VPP_THREE_CAL_A1  (0.047565153f)
// #define FFT_ANTI_INTERFERENCE_VPP_THREE_CAL_A2  (-0.029125011f)
// #define FFT_ANTI_INTERFERENCE_VPP_THREE_REF_MV  (125.0f)

/* 硬件链路始终不变,抗干扰测量模式预留独立宏,当前系数与常规测量模式一致 */
#define FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_C0  (1.011674169f)
#define FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_C1  (0.099462250f)
#define FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_C2  (-0.213984717f)
#define FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_C3  (0.139314951f)
#define FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_A1  (-0.000839940f)
#define FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_A2  (-0.005377709f)
#define FFT_ANTI_INTERFERENCE_AMPLITUDE_FREQ_HZ (500000.0f)
#define FFT_ANTI_INTERFERENCE_AMPLITUDE_REF_MV  (50.0f)
#define FFT_ANTI_INTERFERENCE_PHASE_CAL_C0      (-0.015675453f)
#define FFT_ANTI_INTERFERENCE_PHASE_CAL_C2      (-0.471197182f)
#define FFT_ANTI_INTERFERENCE_PHASE_CAL_C3      (0.523717292f)
#define FFT_ANTI_INTERFERENCE_PHASE_CAL_C4      (-0.602260299f)

#define FFT_ANTI_INTERFERENCE_VPP_CAL_C0        (1.0f)
#define FFT_ANTI_INTERFERENCE_VPP_CAL_F1        (0.0f)
#define FFT_ANTI_INTERFERENCE_VPP_CAL_F2        (0.0f)
#define FFT_ANTI_INTERFERENCE_VPP_CAL_R1        (0.0f)
#define FFT_ANTI_INTERFERENCE_VPP_CAL_FR        (0.0f)
#define FFT_ANTI_INTERFERENCE_VPP_CAL_R2        (0.0f)
#define FFT_ANTI_INTERFERENCE_VPP_FREQ_HZ       (250000.0f)

#define FFT_ANTI_INTERFERENCE_VPP_ODD_CAL_C0    (0.0f)
#define FFT_ANTI_INTERFERENCE_VPP_ODD_CAL_R1    (0.0f)
#define FFT_ANTI_INTERFERENCE_VPP_ODD_CAL_R2    (0.0f)
#define FFT_ANTI_INTERFERENCE_VPP_ODD_FREQ_HZ   (166500.0f)
#define FFT_ANTI_INTERFERENCE_VPP_THREE_CAL_C0  (1.0f)
#define FFT_ANTI_INTERFERENCE_VPP_THREE_CAL_A1  (0.0f)
#define FFT_ANTI_INTERFERENCE_VPP_THREE_CAL_A2  (0.0f)
#define FFT_ANTI_INTERFERENCE_VPP_THREE_REF_MV  (125.0f)

/*注意事项
* FFT 测频结果出现较大误差时必须重新校准  FFT_FREQUENCY_CALIBRATION_FACTOR
*存储新的窗类型必须修改 FFT_Windows_Type_t
*存储新的频谱分析结果必须修改 fft_result_t
*/

/* —— 纯 FFT 运算相关参数 —— */
#define FFT_LEN                              (ADCs_SAMPLE_POINTS)      // FFT 点数跟随采样点数
// #define FFT_LEN                              (1024U)                // 自定义 FFT 点数
#define FFT_PEAK_COUNT                       (5U)                     // 测量的频谱峰数量
#define FFT_PI                               (3.14159265358979323846f) // FFT 专用圆周率
#define FFT_SIGNAL_FREQ_MIN_HZ                (10000.0f)                // 被测信号最低频率
#define FFT_SIGNAL_FREQ_MAX_HZ                (500000.0f)               // 被测信号最高频率
#define FFT_PEAK_SEARCH_FREQ_MIN_HZ           (7000.0f)                 // 峰值搜索下限保留窗函数主瓣余量
#define FFT_PEAK_SEARCH_FREQ_MAX_HZ           (550000.0f)               // 峰值搜索上限保留窗函数主瓣余量
#define FFT_SIGNAL_COMPONENT_COUNT            (5U)                      // 被测信号最多包含的频率分量数
#define FFT_SIGNAL_MAG_MIN_MV                  (1.5f)                    // 参与测量的最小谱线峰值幅度
#define FFT_SIGNAL_MAG_RELATIVE_MIN            (0.01f)                   // 参与测量的谱线相对主分量门限
#define FFT_SIGNAL_RECONSTRUCTION_POINTS       (2048U)                   // 重建一个基频周期时使用的点数
#define FFT_FREQUENCY_GRID_HZ                   (500.0f)                  // 题目信号的500Hz频率网格
#define FFT_FREQUENCY_GRID_SNAP_TOLERANCE_HZ    (250.0f)                  // 频率细化结果吸附到频率网格的最大偏差
#define FFT_HARMONIC_FREQUENCY_TOLERANCE_HZ     (1000.0f)                 // 判断谐波整数倍关系的频率容差
#define FFT_HARMONIC_ORDER_MAX                  (50U)                     // 10kHz基频与500kHz上限对应的最高谐波阶次
#define FFT_VPP_CALIBRATION_FACTOR             (1.0f)               // 根据峰峰值标定得到的电压校准系数
// #define FFT_ANTI_INTERFERENCE_CALIBRATION_DIVISOR (1.337f)              // 抗干扰测量模式的电压校准除数
#define FFT_ANTI_INTERFERENCE_CALIBRATION_DIVISOR (1.0f)                   // 系数与常规测量模式一致
#define FFT_RECONSTRUCTION_NEWTON_ITERATIONS     (6U)                      // 重建波形极值的牛顿迭代次数
#define FFT_RESULT_AVERAGE_COUNT                 (8U)                      // 基频、峰峰值和真有效值的滑动均值帧数
#define FFT_RESULT_MEDIAN_COUNT                  (5U)                      // 均值滤波前抑制异常帧的中值滤波帧数
#define FFT_RESULT_FREQUENCY_RESET_RATIO         (0.05f)                   // 基频变化超过此比例时重置滑动均值
#define FFT_CALIBRATION_PRINT_DECIMATION          (16U)                    // 常规模式校准数据每隔多少帧打印一次
#define FFT_CALIBRATION_TEXT_SIZE                 (640U)                   // 单行校准数据发送缓冲区大小

/* —— 优化 FFT 运算结果相关参数 —— */
#define FFT_FREQUENCY_REFINE_ITERATIONS      (6U)                       // 每个频谱峰的黄金分割搜索次数
#define FFT_FREQUENCY_CALIBRATION_FACTOR     (1.000110f)                // FFT 测频的频率校准系数
#define FFT_GOLDEN_RATIO                     (0.61803398874989484820f)  // 黄金分割系数
#define FFT_FIT_PARAMETER_COUNT              (FFT_SIGNAL_COMPONENT_COUNT * 2U + 1U) // 联合拟合参数数量:1 个直流 +N 组正余弦系数

#if (FFT_LEN > ADCs_FRAME_LEN)
#error "FFT_LEN must be less than or equal to ADCs_FRAME_LEN"
#endif /* FFT_LEN > ADCs_FRAME_LEN */

#if ((FFT_LEN < 32U) || (FFT_LEN > 4096U) || ((FFT_LEN & (FFT_LEN - 1U)) != 0U))
#error "FFT_LEN must be a power of two between 32 and 4096"
#endif

#if (FFT_RESULT_AVERAGE_COUNT == 0U)
#error "FFT_RESULT_AVERAGE_COUNT must be greater than zero"
#endif

#if ((FFT_RESULT_MEDIAN_COUNT == 0U) || ((FFT_RESULT_MEDIAN_COUNT & 1U) == 0U))
#error "FFT_RESULT_MEDIAN_COUNT must be a non-zero odd number"
#endif

/* CMSIS 快速 RFFT 仅保存实信号的非冗余正频率半边
   0号元素保存直流实部,1号元素保存 Nyquist 实部,其余频点按 Re/Im 交错保存 */
#define FFT_RFFT_DC_INDEX                    (0U)
#define FFT_RFFT_NYQUIST_INDEX               (1U)
#define FFT_RFFT_REAL_INDEX(bin)             (2U * (bin))
#define FFT_RFFT_IMAG_INDEX(bin)             (2U * (bin) + 1U)

/* FFT 加窗类型 */
typedef enum
{
    FFT_WINDOW_NONE = 0U,                   // 不加窗相当于加矩形窗
    FFT_WINDOW_HANN,                        // 汉宁窗
    FFT_WINDOW_HAMMING,                     // 汉明窗
    FFT_WINDOW_FLAT_TOP,                    // 平顶窗
    FFT_WINDOW_COUNT,                       // 窗类型总数
} FFT_Windows_Type_t;

/* 存放频谱分析结果的结构体, 其中幅值最大的频谱峰称为主峰 */
typedef struct
{
    bool        valid;                                  // 本帧 FFT 结果是否有效
    float32_t   sample_rate_hz;                         // 此次 FFT 的校准采样率(Hz)
    float32_t   resolution_hz;                          // 校准频率分辨率(Hz)
    float32_t   dc_mv;                                  // 输入直流分量(mV)
    float32_t   main_peak_freq_hz;                      // 主峰频率(Hz)
    uint16_t    main_peak_freq_point;                   // 主峰频点(整数)
    float32_t   main_peak_mag_mv;                       // 主峰幅值(mV)
    float32_t   fundamental_freq_hz;                    // 基频值(Hz)
    float32_t   peak_to_peak_mv;                        // 输入交流信号峰峰值(mV)
    float32_t   true_rms_mv;                            // 输入交流信号真有效值(mV)
    uint16_t    peak_count;                             // 本帧实际找到的频谱峰数量
    uint16_t    harmonic_count;                         // 基波之外的谐波分量数量
    uint16_t    every_peak_harmonic_order[FFT_PEAK_COUNT];// 每个频谱峰相对基频的谐波阶次
    float32_t   every_peak_freq_point[FFT_PEAK_COUNT];  // 按幅值从大到小保存各频谱峰的非整数频点
    float32_t   every_peak_mag_mv[FFT_PEAK_COUNT];      // 按幅值从大到小保存各频谱峰的峰值幅值
    float32_t   every_peak_phase_rad[FFT_PEAK_COUNT];   // 按幅值从大到小保存各频谱峰的正弦初相位
    float32_t   every_peak_phase_deg[FFT_PEAK_COUNT];   // 以基波归零的相对谐波相位(0~360度)
} fft_result_t;

extern float32_t FFT_FreqSpec_Buf  [FFT_LEN];            // 频谱(Hz)
extern float32_t FFT_MagSpec_Buf   [FFT_LEN / 2U + 1U];  // 单边幅值谱(mV)
extern float32_t FFT_PhaseSpec_Buf [FFT_LEN / 2U + 1U];  // 单边相位谱(rad)
extern float32_t IFFT_Buf          [FFT_LEN];            // IFFT 时域输出(mV)
extern float32_t FFT_ReconstructedWave_Buf[FFT_SIGNAL_RECONSTRUCTION_POINTS];// 按频谱分量重建的一个基频周期波形(mV)
extern float32_t FFT_50OhmCalibrationFactor;              // 上电默认1.0,按键切换1.0与0.5
extern fft_result_t FFT_SpecAnalyzer_Result;                          // FFT 频谱分析结果

/* FFT_FreqSpec_Process 不加窗,FFT_MagSpec_Process 和 FFT_PhaseSpec_Process 按参数选择窗类型 */
void FFT_Init(void);                                                // 初始化 FFT 实例及缓冲区
void FFT_ResultAverage_Reset(void);                                 // 清空频率和有效值的滑动平均状态
bool FFT_FreqSpec_Process(const float32_t *input_data,
                          uint32_t sample_rate_hz);                 // 不加窗,计算频谱
bool FFT_MagSpec_Process(const float32_t *input_data,
                         FFT_Windows_Type_t window_type);           // 按指定窗类型计算单边幅值谱
bool FFT_PhaseSpec_Process(const float32_t *input_data,
                           FFT_Windows_Type_t window_type);         // 按指定窗类型计算单边相位谱
bool IFFT_Process(const float32_t *input_data);                     // 还原时域数据
void FFT_Result_Print(const fft_result_t *result);                  // USART1 打印基频值、峰峰值和真有效值
void FFT_Calibration_Print(const float32_t *samples,
                           uint32_t block_sequence);                // 常规模式校准接口,USART1发送CAL数据
void FFT_AntiInterferenceCalibration_Print(const float32_t *samples,
                                           uint32_t block_sequence);// 抗干扰模式校准接口,USART1发送ACAL数据

/* true: 本块已由相位热路径处理；false: 必须执行原完整FFT并调用Observe。 */
bool FFT_PhaseWindow_Process(const float32_t *samples, uint32_t sample_rate_hz,
                            uint32_t sequence, uint32_t now_ms);
void FFT_PhaseWindow_ObserveFullFrame(bool valid, const float32_t *samples,
                                     uint32_t sample_rate_hz,
                                     uint32_t sequence, uint32_t now_ms);
void FFT_PhaseWindow_RecordCycles(uint32_t cycles);
void FFT_PhaseWindow_Print(uint32_t now_ms);
/* 只替换已完成有效窗口的显示相位，不改CAL或正弦初相位/重建波形。 */
bool FFT_PhaseWindow_ApplyForDisplay(void);

#endif /* FFT_H */

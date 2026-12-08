#include "FFT.h"
#include "FFT_Window_Coeffs.h"
#include "usart.h"
#include <math.h>

#if defined(__CC_ARM)
#define FFT_CCM_DATA __attribute__((section("FFT_CCM"), zero_init))
#define FFT_SRAM2_DATA __attribute__((section("FFT_SRAM2"), zero_init))
#elif defined(__GNUC__)
#define FFT_CCM_DATA __attribute__((section("FFT_CCM")))
#define FFT_SRAM2_DATA __attribute__((section("FFT_SRAM2")))
#else
#define FFT_CCM_DATA
#define FFT_SRAM2_DATA
#endif

float32_t           FFT_FreqSpec_Buf [FFT_LEN];                 // 频谱(Hz)
float32_t           FFT_MagSpec_Buf  [FFT_LEN / 2U + 1U];       // 单边幅值谱(mV)
float32_t           FFT_PhaseSpec_Buf[FFT_LEN / 2U + 1U];       // 单边相位谱(rad)
float32_t           IFFT_Buf         [FFT_LEN] FFT_SRAM2_DATA;  // IFFT 时域输出(mV)
float32_t           FFT_ReconstructedWave_Buf[FFT_SIGNAL_RECONSTRUCTION_POINTS];// 按频谱分量重建的一个基频周期波形(mV)
float32_t           FFT_50OhmCalibrationFactor = 1.0f;          // 上电默认电压倍率1.0
fft_result_t        FFT_SpecAnalyzer_Result;                                 //   FFT 频谱分析结果

static arm_rfft_fast_instance_f32 FFT_RFFT_Instance;            // CMSIS 快速实数 FFT 实例
static bool         FFT_RFFT_Ready;                             // RFFT 初始化成功标志

/* 四种处理函数不会并行执行,共用一套时域输入/RFFT打包输入工作区 */
static float32_t FFT_Input_Workspace[FFT_LEN] FFT_CCM_DATA;

typedef struct
{
    float32_t value[FFT_RESULT_MEDIAN_COUNT];
    uint16_t index;
    uint16_t count;
} FFT_ResultMedianState_t;

typedef struct
{
    float32_t frequency_hz[FFT_RESULT_AVERAGE_COUNT];
    float32_t peak_to_peak_mv[FFT_RESULT_AVERAGE_COUNT];
    float32_t true_rms_mv[FFT_RESULT_AVERAGE_COUNT];
    float32_t harmonic_magnitude_mv[FFT_HARMONIC_ORDER_MAX + 1U][FFT_RESULT_AVERAGE_COUNT];
    float32_t frequency_sum;
    float32_t peak_to_peak_sum;
    float32_t true_rms_sum;
    float32_t harmonic_magnitude_sum[FFT_HARMONIC_ORDER_MAX + 1U];
    uint16_t harmonic_index[FFT_HARMONIC_ORDER_MAX + 1U];
    uint16_t harmonic_count[FFT_HARMONIC_ORDER_MAX + 1U];
    uint16_t index;
    uint16_t count;
    FFT_ResultMedianState_t peak_to_peak_median;
    FFT_ResultMedianState_t true_rms_median;
    FFT_ResultMedianState_t harmonic_median[FFT_HARMONIC_ORDER_MAX + 1U];
} FFT_ResultAverageState_t;

static FFT_ResultAverageState_t FFT_ResultAverageState; // 三项测量结果的滑动均值状态
static float32_t FFT_FittedFundamentalBin;
static fft_result_t FFT_CalibrationFrameResult;
static uint32_t FFT_CalibrationPrintDivider;

/* 相位窗口用连续基频和未经幅值校准的联合拟合结果建立模型。 */
static struct
{
    float32_t fundamental_hz;
    float32_t magnitude_mv[FFT_SIGNAL_COMPONENT_COUNT];
    uint16_t order[FFT_SIGNAL_COMPONENT_COUNT];
    uint16_t count;
} FFT_PhaseWindowSeed;

static void FFT_PhaseWindow_Init(void);
static void FFT_PhaseWindow_Reset(void);
static bool FFT_PhaseWindow_IsVerifying(void);
static char FFT_CalibrationPrintText[FFT_CALIBRATION_TEXT_SIZE];

/* RFFT 临时区在频谱生成后即可释放,随后联合拟合才使用矩阵工作区
   两个阶段生命周期不重叠,所以使用联合体复用 CCM */
typedef union
{
    float32_t FFT_RFFT_Work_Buf[FFT_LEN];
    struct
    {
        float32_t FFT_Fit_Matrix  [FFT_FIT_PARAMETER_COUNT][FFT_FIT_PARAMETER_COUNT];// 联合最小二乘法正规方程系数矩阵
        float32_t FFT_Fit_Vector  [FFT_FIT_PARAMETER_COUNT];        // 联合最小二乘法右端向量
        float32_t FFT_Fit_Solution[FFT_FIT_PARAMETER_COUNT];        // 联合最小二乘法求解结果
        float32_t FFT_Fit_Basis   [FFT_FIT_PARAMETER_COUNT];        // 当前采样点的直流、余弦和正弦基函数值
    } Fit;
} FFT_Calculate_Workspace_t;

static FFT_Calculate_Workspace_t FFT_Calculate_Workspace FFT_CCM_DATA; // RFFT临时区/联合拟合工作区

/* 宏只给共享工作区提供各处理阶段名称,不会额外分配内存 */
#define FFT_FreqSpec_Input_Buf  FFT_Input_Workspace
#define FFT_MagSpec_Input_Buf   FFT_Input_Workspace
#define FFT_PhaseSpec_Input_Buf FFT_Input_Workspace
#define IFFT_Input_Buf          FFT_Input_Workspace
#define FFT_RFFT_Work_Buf       FFT_Calculate_Workspace.FFT_RFFT_Work_Buf
#define FFT_Fit_Matrix          FFT_Calculate_Workspace.Fit.FFT_Fit_Matrix
#define FFT_Fit_Vector          FFT_Calculate_Workspace.Fit.FFT_Fit_Vector
#define FFT_Fit_Solution        FFT_Calculate_Workspace.Fit.FFT_Fit_Solution
#define FFT_Fit_Basis           FFT_Calculate_Workspace.Fit.FFT_Fit_Basis

static float32_t FFT_GetVoltageMeasurementScale(void)
{
    float32_t voltage_scale = FFT_50OhmCalibrationFactor *
                              FFT_VPP_CALIBRATION_FACTOR;

    if(CurrentMeasurementMode == MEASUREMENT_MODE_ANTI_INTERFERENCE)
        voltage_scale /= FFT_ANTI_INTERFERENCE_CALIBRATION_DIVISOR;
    return voltage_scale;
}

static float32_t FFT_GetConventionalAmplitudeCalibrationFactor(
    float32_t frequency_hz,
    float32_t amplitude_mv)
{
    float32_t normalized_frequency =
        frequency_hz / FFT_CONVENTIONAL_AMPLITUDE_FREQ_HZ;
    float32_t normalized_amplitude =
        amplitude_mv / FFT_CONVENTIONAL_AMPLITUDE_REF_MV;
    float32_t frequency_square;
    float32_t amplitude_weight;
    float32_t calibration_factor;

    if(normalized_frequency < 0.0f) normalized_frequency = 0.0f;
    if(normalized_frequency > 1.0f) normalized_frequency = 1.0f;
    if(normalized_amplitude < 0.0f) normalized_amplitude = 0.0f;
    if(normalized_amplitude > 1.0f) normalized_amplitude = 1.0f;

    frequency_square = normalized_frequency * normalized_frequency;
    amplitude_weight = 1.0f - normalized_amplitude;
    calibration_factor = FFT_CONVENTIONAL_AMPLITUDE_CAL_C0 +
        FFT_CONVENTIONAL_AMPLITUDE_CAL_C1 * normalized_frequency +
        FFT_CONVENTIONAL_AMPLITUDE_CAL_C2 * frequency_square +
        FFT_CONVENTIONAL_AMPLITUDE_CAL_C3 * frequency_square *
            normalized_frequency +
        FFT_CONVENTIONAL_AMPLITUDE_CAL_A1 * normalized_frequency *
            amplitude_weight +
        FFT_CONVENTIONAL_AMPLITUDE_CAL_A2 * frequency_square *
            amplitude_weight;

    if(calibration_factor < 0.95f) calibration_factor = 0.95f;
    if(calibration_factor > 1.10f) calibration_factor = 1.10f;
    return calibration_factor;
}

static float32_t FFT_GetConventionalPhaseCalibrationRad(
    float32_t frequency_hz)
{
    float32_t normalized_frequency =
        frequency_hz / FFT_CONVENTIONAL_AMPLITUDE_FREQ_HZ;
    float32_t frequency_square;

    if(normalized_frequency < 0.0f) normalized_frequency = 0.0f;
    if(normalized_frequency > 1.0f) normalized_frequency = 1.0f;
    frequency_square = normalized_frequency * normalized_frequency;
    return FFT_CONVENTIONAL_PHASE_CAL_C0 +
        FFT_CONVENTIONAL_PHASE_CAL_C2 * frequency_square +
        FFT_CONVENTIONAL_PHASE_CAL_C3 * frequency_square *
            normalized_frequency +
        FFT_CONVENTIONAL_PHASE_CAL_C4 * frequency_square *
        frequency_square;
}

static float32_t FFT_GetWeakFundamentalPhaseCorrectionRad(float32_t raw_peak_mv)
{
    const float32_t full_correction_peak_mv = 5.0f;
    const float32_t zero_correction_peak_mv = 9.5f;
    float32_t weight = (zero_correction_peak_mv - raw_peak_mv) /
                       (zero_correction_peak_mv - full_correction_peak_mv);

    if(weight < 0.0f) weight = 0.0f;
    if(weight > 1.0f) weight = 1.0f;
    return weight * 0.000796358831f;
}

static float32_t FFT_GetAntiInterferencePhaseCalibrationRad(
    float32_t frequency_hz)
{
    float32_t normalized_frequency =
        frequency_hz / FFT_ANTI_INTERFERENCE_AMPLITUDE_FREQ_HZ;
    float32_t frequency_square;

    if(normalized_frequency < 0.0f) normalized_frequency = 0.0f;
    if(normalized_frequency > 1.0f) normalized_frequency = 1.0f;
    frequency_square = normalized_frequency * normalized_frequency;
    return FFT_ANTI_INTERFERENCE_PHASE_CAL_C0 +
        FFT_ANTI_INTERFERENCE_PHASE_CAL_C2 * frequency_square +
        FFT_ANTI_INTERFERENCE_PHASE_CAL_C3 * frequency_square *
            normalized_frequency +
        FFT_ANTI_INTERFERENCE_PHASE_CAL_C4 * frequency_square *
        frequency_square;
}

static float32_t FFT_GetAntiInterferenceAmplitudeCalibrationFactor(
    float32_t frequency_hz,
    float32_t amplitude_mv)
{
    float32_t normalized_frequency =
        frequency_hz / FFT_ANTI_INTERFERENCE_AMPLITUDE_FREQ_HZ;
    float32_t normalized_amplitude =
        amplitude_mv / FFT_ANTI_INTERFERENCE_AMPLITUDE_REF_MV;
    float32_t frequency_square;
    float32_t amplitude_weight;
    float32_t calibration_factor;

    if(normalized_frequency < 0.0f) normalized_frequency = 0.0f;
    if(normalized_frequency > 1.0f) normalized_frequency = 1.0f;
    if(normalized_amplitude < 0.0f) normalized_amplitude = 0.0f;
    if(normalized_amplitude > 1.0f) normalized_amplitude = 1.0f;

    frequency_square = normalized_frequency * normalized_frequency;
    amplitude_weight = 1.0f - normalized_amplitude;
    calibration_factor = FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_C0 +
        FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_C1 * normalized_frequency +
        FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_C2 * frequency_square +
        FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_C3 * frequency_square *
            normalized_frequency +
        FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_A1 * normalized_frequency *
            amplitude_weight +
        FFT_ANTI_INTERFERENCE_AMPLITUDE_CAL_A2 * frequency_square *
            amplitude_weight;

    if(calibration_factor < 0.95f) calibration_factor = 0.95f;
    if(calibration_factor > 1.10f) calibration_factor = 1.10f;
    return calibration_factor;
}

static float32_t FFT_GetAntiInterferencePeakToPeakCalibrationFactor(void)
{
    float32_t fundamental_magnitude_mv = 0.0f;
    float32_t second_harmonic_magnitude_mv = 0.0f;
    float32_t third_harmonic_magnitude_mv = 0.0f;
    float32_t total_magnitude_mv = 0.0f;
    float32_t normalized_frequency;
    float32_t harmonic_ratio;
    float32_t calibration_factor;
    uint16_t peak;

    if(FFT_SpecAnalyzer_Result.peak_count != 2U &&
       FFT_SpecAnalyzer_Result.peak_count != 3U)
    {
        return 1.0f;
    }
    for(peak = 0U; peak < FFT_SpecAnalyzer_Result.peak_count; peak++)
    {
        total_magnitude_mv +=
            FFT_SpecAnalyzer_Result.every_peak_mag_mv[peak];
        if(FFT_SpecAnalyzer_Result.every_peak_harmonic_order[peak] == 1U)
        {
            fundamental_magnitude_mv =
                FFT_SpecAnalyzer_Result.every_peak_mag_mv[peak];
        }
        else if(FFT_SpecAnalyzer_Result.every_peak_harmonic_order[peak] == 2U)
        {
            second_harmonic_magnitude_mv =
                FFT_SpecAnalyzer_Result.every_peak_mag_mv[peak];
        }
        else if(FFT_SpecAnalyzer_Result.every_peak_harmonic_order[peak] == 3U)
        {
            third_harmonic_magnitude_mv =
                FFT_SpecAnalyzer_Result.every_peak_mag_mv[peak];
        }
    }
    if(FFT_SpecAnalyzer_Result.peak_count == 3U)
    {
        float32_t normalized_total_magnitude = total_magnitude_mv /
            FFT_ANTI_INTERFERENCE_VPP_THREE_REF_MV;

        if(normalized_total_magnitude < 0.2f)
            normalized_total_magnitude = 0.2f;
        if(normalized_total_magnitude > 1.0f)
            normalized_total_magnitude = 1.0f;
        calibration_factor = FFT_ANTI_INTERFERENCE_VPP_THREE_CAL_C0 +
            FFT_ANTI_INTERFERENCE_VPP_THREE_CAL_A1 *
                normalized_total_magnitude +
            FFT_ANTI_INTERFERENCE_VPP_THREE_CAL_A2 *
                normalized_total_magnitude * normalized_total_magnitude;
        return calibration_factor;
    }
    if(fundamental_magnitude_mv <= 0.0f)
    {
        return 1.0f;
    }

    if(second_harmonic_magnitude_mv > 0.0f)
    {
        normalized_frequency = FFT_SpecAnalyzer_Result.fundamental_freq_hz /
                               FFT_ANTI_INTERFERENCE_VPP_FREQ_HZ;
        if(normalized_frequency < 0.0f) normalized_frequency = 0.0f;
        if(normalized_frequency > 1.0f) normalized_frequency = 1.0f;
        harmonic_ratio = second_harmonic_magnitude_mv /
            (fundamental_magnitude_mv + second_harmonic_magnitude_mv);

        calibration_factor = FFT_ANTI_INTERFERENCE_VPP_CAL_C0 +
            FFT_ANTI_INTERFERENCE_VPP_CAL_F1 * normalized_frequency +
            FFT_ANTI_INTERFERENCE_VPP_CAL_F2 * normalized_frequency *
                normalized_frequency +
            FFT_ANTI_INTERFERENCE_VPP_CAL_R1 * harmonic_ratio +
            FFT_ANTI_INTERFERENCE_VPP_CAL_FR * normalized_frequency *
                harmonic_ratio +
            FFT_ANTI_INTERFERENCE_VPP_CAL_R2 * harmonic_ratio * harmonic_ratio;
        if(calibration_factor < 1.0f) calibration_factor = 1.0f;
        if(calibration_factor > 1.04f) calibration_factor = 1.04f;
    }
    else if(third_harmonic_magnitude_mv > 0.0f)
    {
        normalized_frequency = FFT_SpecAnalyzer_Result.fundamental_freq_hz /
                               FFT_ANTI_INTERFERENCE_VPP_ODD_FREQ_HZ;
        if(normalized_frequency < 0.0f) normalized_frequency = 0.0f;
        if(normalized_frequency > 1.0f) normalized_frequency = 1.0f;
        harmonic_ratio = third_harmonic_magnitude_mv /
            (fundamental_magnitude_mv + third_harmonic_magnitude_mv);
        calibration_factor = 1.0f + normalized_frequency *
            (FFT_ANTI_INTERFERENCE_VPP_ODD_CAL_C0 +
             FFT_ANTI_INTERFERENCE_VPP_ODD_CAL_R1 * harmonic_ratio +
             FFT_ANTI_INTERFERENCE_VPP_ODD_CAL_R2 * harmonic_ratio *
                 harmonic_ratio);
        if(calibration_factor < 0.99f) calibration_factor = 0.99f;
        if(calibration_factor > 1.01f) calibration_factor = 1.01f;
    }
    else
    {
        calibration_factor = 1.0f;
    }
    return calibration_factor;
}

/* 在指定非整数频点上同时拟合直流、余弦和正弦分量
   samples:输入的 FFT_LEN 个时域采样点
   bin:待拟合的非整数频点
   amplitude:返回该频率分量的峰值幅度
   dc:可选输出参数,非 NULL 时返回拟合的直流分量
   返回值:该频率分量解释的能量,用于比较不同候选频点 */
static float32_t FFT_FitTone(const float32_t *samples, float32_t bin, float32_t *amplitude, float32_t *dc)
{
    float32_t angular_step = 2.0f * FFT_PI * bin / FFT_LEN;
    float32_t cos_step = arm_cos_f32(angular_step);
    float32_t sin_step = arm_sin_f32(angular_step);
    float32_t cos_value = 1.0f;
    float32_t sin_value = 0.0f;
    float32_t weight_sum = 0.0f;
    float32_t cos_sum = 0.0f;
    float32_t sin_sum = 0.0f;
    float32_t cos_square_sum = 0.0f;
    float32_t sin_square_sum = 0.0f;
    float32_t cos_sin_sum = 0.0f;
    float32_t sample_sum = 0.0f;
    float32_t sample_cos_sum = 0.0f;
    float32_t sample_sin_sum = 0.0f;
    float32_t cos_coefficient;
    float32_t sin_coefficient;
    float32_t determinant;
    float32_t fitted_energy;
    uint16_t i;

    for (i = 0U; i < FFT_LEN; i++)
    {
        float32_t weight = 1.0f;                                   // 频率谱测频拟合不加窗
        float32_t sample = samples[i];
        float32_t next_cos;

        weight_sum += weight;
        cos_sum += weight * cos_value;
        sin_sum += weight * sin_value;
        cos_square_sum += weight * cos_value * cos_value;
        sin_square_sum += weight * sin_value * sin_value;
        cos_sin_sum += weight * cos_value * sin_value;
        sample_sum += weight * sample;
        sample_cos_sum += weight * sample * cos_value;
        sample_sin_sum += weight * sample * sin_value;

        next_cos = cos_value * cos_step - sin_value * sin_step;
        sin_value = sin_value * cos_step + cos_value * sin_step;
        cos_value = next_cos;

        if (((i & 0x7FU) == 0x7FU) && (i + 1U < FFT_LEN))
        {
            float32_t oscillator_amplitude;

            arm_sqrt_f32(cos_value * cos_value + sin_value * sin_value, &oscillator_amplitude);
            if (oscillator_amplitude != 0.0f)
            {
                cos_value /= oscillator_amplitude;
                sin_value /= oscillator_amplitude;
            }
        }
    }

    if (weight_sum == 0.0f)
    {
        *amplitude = 0.0f;
        if (dc != NULL) *dc = 0.0f;
        return 0.0f;
    }

    cos_square_sum -= cos_sum * cos_sum / weight_sum;
    sin_square_sum -= sin_sum * sin_sum / weight_sum;
    cos_sin_sum -= cos_sum * sin_sum / weight_sum;
    sample_cos_sum -= sample_sum * cos_sum / weight_sum;
    sample_sin_sum -= sample_sum * sin_sum / weight_sum;
    determinant = cos_square_sum * sin_square_sum - cos_sin_sum * cos_sin_sum;

    if (determinant <= 0.0f)
    {
        *amplitude = 0.0f;
        if (dc != NULL) *dc = sample_sum / weight_sum;
        return 0.0f;
    }

    cos_coefficient = (sample_cos_sum * sin_square_sum - sample_sin_sum * cos_sin_sum) / determinant;
    sin_coefficient = (sample_sin_sum * cos_square_sum - sample_cos_sum * cos_sin_sum) / determinant;
    arm_sqrt_f32(cos_coefficient * cos_coefficient + sin_coefficient * sin_coefficient, amplitude);
    if (dc != NULL) *dc = (sample_sum - cos_coefficient * cos_sum - sin_coefficient * sin_sum) / weight_sum;
    fitted_energy = cos_coefficient * sample_cos_sum + sin_coefficient * sample_sin_sum;

    return (fitted_energy > 0.0f) ? fitted_energy : 0.0f;
}

/* 在 FFT 粗测频点附近搜索拟合能量最大的频点
   samples:输入的 FFT_LEN 个时域采样点
   coarse_bin:FFT 和三点抛物线插值得到的粗测非整数频点
   amplitude:返回细化频点处的峰值幅度
   返回值:黄金分割搜索得到的细化非整数频点 */
static float32_t FFT_RefinePeakBin(const float32_t *samples, float32_t coarse_bin, float32_t *amplitude)
{
    float32_t left = coarse_bin - 1.0f;
    float32_t right = coarse_bin + 1.0f;
    float32_t x1;
    float32_t x2;
    float32_t amplitude_tmp;
    float32_t score1;
    float32_t score2;
    uint16_t i;

    if (left < 0.5f) left = 0.5f;
    if (right > (FFT_LEN / 2.0f - 0.5f)) right = FFT_LEN / 2.0f - 0.5f;

    x1 = right - FFT_GOLDEN_RATIO * (right - left);
    x2 = left + FFT_GOLDEN_RATIO * (right - left);
    score1 = FFT_FitTone(samples, x1, &amplitude_tmp, NULL);
    score2 = FFT_FitTone(samples, x2, &amplitude_tmp, NULL);

    for (i = 0U; i < FFT_FREQUENCY_REFINE_ITERATIONS; i++)
    {
        if (score1 < score2)
        {
            left = x1;
            x1 = x2;
            score1 = score2;
            x2 = left + FFT_GOLDEN_RATIO * (right - left);
            score2 = FFT_FitTone(samples, x2, &amplitude_tmp, NULL);
        }
        else
        {
            right = x2;
            x2 = x1;
            score2 = score1;
            x1 = right - FFT_GOLDEN_RATIO * (right - left);
            score1 = FFT_FitTone(samples, x1, &amplitude_tmp, NULL);
        }
    }

    coarse_bin = 0.5f * (left + right);
    FFT_FitTone(samples, coarse_bin, amplitude, NULL);

    return coarse_bin;
}

/* FFT_FreqSpec_Process 不加窗,固定按矩形窗主瓣宽度排除相邻频谱峰 */
static uint16_t FFT_GetPeakExclusionRadius(void)
{
    return 4U;
}

/* 判断指定频点是否为局部极大值
   bin:待检查的整数频点
   返回值:true 为局部频谱峰,false 为非频谱峰 */
static bool FFT_IsLocalPeak(uint16_t bin)
{
    float32_t left = (bin > 1U) ? FFT_MagSpec_Buf[bin - 1U] : 0.0f;
    float32_t center = FFT_MagSpec_Buf[bin];
    float32_t right = (bin < (FFT_LEN / 2U - 1U)) ? FFT_MagSpec_Buf[bin + 1U] : 0.0f;

    return (center > 0.0f) && (center > left) && (center >= right);
}

/* 判断候选频点是否落入已选频谱峰的排除范围
   bin:待检查的整数频点
   selected_bins:已选频谱峰的非整数频点数组
   selected_count:已选频谱峰数量
   radius:频谱峰排除半径,单位为频点
   返回值:true 表示需要排除,false 表示可作为新的候选峰 */
static bool FFT_IsPeakSuppressed(uint16_t bin, const float32_t *selected_bins, uint16_t selected_count, uint16_t radius)
{
    uint16_t i;

    for (i = 0U; i < selected_count; i++)
    {
        float32_t distance = selected_bins[i] - bin;

        if (distance < 0.0f) distance = -distance;
        if (distance <= radius) return true;
    }

    return false;
}

/* 用主峰及左右相邻频点做三点抛物线插值
   bin:局部最大幅值所在的整数频点
   返回值:相对于 bin 的频点偏移量,范围限制在 -0.5 ~ 0.5 */
static float32_t FFT_GetParabolicOffset(uint16_t bin)
{
    float32_t offset = 0.0f;

    if ((bin > 1U) && (bin < (FFT_LEN / 2U - 1U)))
    {
        float32_t left = FFT_MagSpec_Buf[bin - 1U];
        float32_t center = FFT_MagSpec_Buf[bin];
        float32_t right = FFT_MagSpec_Buf[bin + 1U];
        float32_t denominator = left - 2.0f * center + right;

        if (denominator != 0.0f)
        {
            offset = 0.5f * (left - right) / denominator;
            if (offset > 0.5f)
            {
                offset = 0.5f;
            }
            else if (offset < -0.5f)
            {
                offset = -0.5f;
            }
        }
    }

    return offset;
}

/* 对所有已选频率同时拟合直流、余弦和正弦系数
   samples:输入的 FFT_LEN 个时域采样点
   bins:已细化的非整数频点数组
   peak_count:参与联合拟合的频谱峰数量
   dc:返回联合拟合的直流分量
   amplitudes:返回每个频谱峰的峰值幅度数组
   phases:返回每个频谱峰按正弦表达的初相位数组
   返回值:true 表示正规方程求解成功,false 表示矩阵奇异或无法求解 */
static bool FFT_FitMultipleTones(const float32_t *samples, const float32_t *bins, uint16_t peak_count,
                                 float32_t *dc, float32_t *amplitudes, float32_t *phases)
{
    float32_t cos_step[FFT_PEAK_COUNT];
    float32_t sin_step[FFT_PEAK_COUNT];
    float32_t cos_value[FFT_PEAK_COUNT];
    float32_t sin_value[FFT_PEAK_COUNT];
    uint16_t dimension = peak_count * 2U + 1U;
    uint16_t i;
    uint16_t row;
    uint16_t column;
    uint16_t peak;

    memset(FFT_Fit_Matrix, 0, sizeof(FFT_Fit_Matrix));
    memset(FFT_Fit_Vector, 0, sizeof(FFT_Fit_Vector));
    memset(FFT_Fit_Solution, 0, sizeof(FFT_Fit_Solution));

    for (peak = 0U; peak < peak_count; peak++)
    {
        float32_t angular_step = 2.0f * FFT_PI * bins[peak] / FFT_LEN;

        cos_step[peak] = arm_cos_f32(angular_step);
        sin_step[peak] = arm_sin_f32(angular_step);
        cos_value[peak] = 1.0f;
        sin_value[peak] = 0.0f;
    }

    for (i = 0U; i < FFT_LEN; i++)
    {
        float32_t weight = 1.0f;                                   // 联合拟合保持不加窗
        float32_t sample = samples[i];

        FFT_Fit_Basis[0] = 1.0f;
        for (peak = 0U; peak < peak_count; peak++)
        {
            FFT_Fit_Basis[2U * peak + 1U] = cos_value[peak];
            FFT_Fit_Basis[2U * peak + 2U] = sin_value[peak];
        }

        for (row = 0U; row < dimension; row++)
        {
            FFT_Fit_Vector[row] += weight * sample * FFT_Fit_Basis[row];
            for (column = row; column < dimension; column++)
            {
                FFT_Fit_Matrix[row][column] += weight * FFT_Fit_Basis[row] * FFT_Fit_Basis[column];
            }
        }

        for (peak = 0U; peak < peak_count; peak++)
        {
            float32_t next_cos = cos_value[peak] * cos_step[peak] - sin_value[peak] * sin_step[peak];

            sin_value[peak] = sin_value[peak] * cos_step[peak] + cos_value[peak] * sin_step[peak];
            cos_value[peak] = next_cos;

            if (((i & 0x7FU) == 0x7FU) && (i + 1U < FFT_LEN))
            {
                float32_t oscillator_amplitude;

                arm_sqrt_f32(cos_value[peak] * cos_value[peak] + sin_value[peak] * sin_value[peak], &oscillator_amplitude);
                if (oscillator_amplitude != 0.0f)
                {
                    cos_value[peak] /= oscillator_amplitude;
                    sin_value[peak] /= oscillator_amplitude;
                }
            }
        }
    }

    for (row = 0U; row < dimension; row++)
    {
        for (column = row + 1U; column < dimension; column++)
        {
            FFT_Fit_Matrix[column][row] = FFT_Fit_Matrix[row][column];
        }
    }

    for (column = 0U; column < dimension; column++)
    {
        uint16_t pivot_row = column;
        float32_t pivot_abs = FFT_Fit_Matrix[column][column];

        if (pivot_abs < 0.0f) pivot_abs = -pivot_abs;
        for (row = column + 1U; row < dimension; row++)
        {
            float32_t candidate_abs = FFT_Fit_Matrix[row][column];

            if (candidate_abs < 0.0f) candidate_abs = -candidate_abs;
            if (candidate_abs > pivot_abs)
            {
                pivot_abs = candidate_abs;
                pivot_row = row;
            }
        }

        if (pivot_abs <= 0.000001f) return false;

        if (pivot_row != column)
        {
            float32_t swap_value;

            for (i = column; i < dimension; i++)
            {
                swap_value = FFT_Fit_Matrix[column][i];
                FFT_Fit_Matrix[column][i] = FFT_Fit_Matrix[pivot_row][i];
                FFT_Fit_Matrix[pivot_row][i] = swap_value;
            }
            swap_value = FFT_Fit_Vector[column];
            FFT_Fit_Vector[column] = FFT_Fit_Vector[pivot_row];
            FFT_Fit_Vector[pivot_row] = swap_value;
        }

        for (row = column + 1U; row < dimension; row++)
        {
            float32_t factor = FFT_Fit_Matrix[row][column] / FFT_Fit_Matrix[column][column];

            FFT_Fit_Matrix[row][column] = 0.0f;
            for (i = column + 1U; i < dimension; i++)
            {
                FFT_Fit_Matrix[row][i] -= factor * FFT_Fit_Matrix[column][i];
            }
            FFT_Fit_Vector[row] -= factor * FFT_Fit_Vector[column];
        }
    }

    for (row = dimension; row > 0U; row--)
    {
        uint16_t solution_index = row - 1U;
        float32_t solution_value = FFT_Fit_Vector[solution_index];

        for (column = solution_index + 1U; column < dimension; column++)
        {
            solution_value -= FFT_Fit_Matrix[solution_index][column] * FFT_Fit_Solution[column];
        }
        FFT_Fit_Solution[solution_index] = solution_value / FFT_Fit_Matrix[solution_index][solution_index];
    }

    *dc = FFT_Fit_Solution[0];
    for (peak = 0U; peak < peak_count; peak++)
    {
        float32_t cos_coefficient = FFT_Fit_Solution[2U * peak + 1U];
        float32_t sin_coefficient = FFT_Fit_Solution[2U * peak + 2U];

        arm_sqrt_f32(cos_coefficient * cos_coefficient + sin_coefficient * sin_coefficient, &amplitudes[peak]);
        phases[peak] = atan2f(cos_coefficient, sin_coefficient);
    }

    return true;
}

/* 把细化频率吸附到题目规定的500Hz频率网格 */
static float32_t FFT_SnapFrequencyToGrid(float32_t frequency_hz)
{
    float32_t grid_frequency = floorf(frequency_hz / FFT_FREQUENCY_GRID_HZ + 0.5f) *
                               FFT_FREQUENCY_GRID_HZ;
    float32_t difference = frequency_hz - grid_frequency;

    if(difference < 0.0f) difference = -difference;
    return (difference <= FFT_FREQUENCY_GRID_SNAP_TOLERANCE_HZ) ?
           grid_frequency : frequency_hz;
}

/* 从已细化频谱峰中选择基波和最多两个整数次谐波 */
static uint16_t FFT_SelectHarmonicComponents(uint16_t detected_count)
{
    bool eligible[FFT_PEAK_COUNT] = {false};
    uint16_t best_indices[FFT_SIGNAL_COMPONENT_COUNT] = {0U};
    uint16_t best_orders[FFT_SIGNAL_COMPONENT_COUNT] = {0U};
    uint16_t candidate_indices[FFT_SIGNAL_COMPONENT_COUNT];
    uint16_t candidate_orders[FFT_SIGNAL_COMPONENT_COUNT];
    float32_t output_bins[FFT_SIGNAL_COMPONENT_COUNT];
    float32_t output_magnitudes[FFT_SIGNAL_COMPONENT_COUNT];
    float32_t output_phases[FFT_SIGNAL_COMPONENT_COUNT];
    uint16_t output_orders[FFT_SIGNAL_COMPONENT_COUNT];
    float32_t maximum_magnitude = 0.0f;
    float32_t magnitude_threshold;
    float32_t best_score = 0.0f;
    uint16_t best_count = 0U;
    uint16_t base_index;
    uint16_t i;

    if(detected_count > FFT_PEAK_COUNT) detected_count = FFT_PEAK_COUNT;
    for(i = 0U; i < detected_count; i++)
    {
        float32_t frequency_hz = FFT_SnapFrequencyToGrid(
            FFT_SpecAnalyzer_Result.every_peak_freq_point[i] *
            FFT_SpecAnalyzer_Result.resolution_hz);

        if(frequency_hz >= FFT_SIGNAL_FREQ_MIN_HZ &&
           frequency_hz <= FFT_SIGNAL_FREQ_MAX_HZ &&
           FFT_SpecAnalyzer_Result.every_peak_mag_mv[i] > maximum_magnitude)
        {
            maximum_magnitude = FFT_SpecAnalyzer_Result.every_peak_mag_mv[i];
        }
    }

    magnitude_threshold = maximum_magnitude * FFT_SIGNAL_MAG_RELATIVE_MIN;
    if(magnitude_threshold < FFT_SIGNAL_MAG_MIN_MV)
        magnitude_threshold = FFT_SIGNAL_MAG_MIN_MV;

    for(i = 0U; i < detected_count; i++)
    {
        float32_t frequency_hz = FFT_SnapFrequencyToGrid(
            FFT_SpecAnalyzer_Result.every_peak_freq_point[i] *
            FFT_SpecAnalyzer_Result.resolution_hz);

        eligible[i] = frequency_hz >= FFT_SIGNAL_FREQ_MIN_HZ &&
                      frequency_hz <= FFT_SIGNAL_FREQ_MAX_HZ &&
                      FFT_SpecAnalyzer_Result.every_peak_mag_mv[i] >= magnitude_threshold;
    }

    for(base_index = 0U; base_index < detected_count; base_index++)
    {
        float32_t base_frequency_hz;
        float32_t candidate_score;
        uint16_t candidate_count = 1U;

        if(!eligible[base_index]) continue;
        base_frequency_hz =
            FFT_SpecAnalyzer_Result.every_peak_freq_point[base_index] *
            FFT_SpecAnalyzer_Result.resolution_hz;
        candidate_indices[0] = base_index;
        candidate_orders[0] = 1U;
        candidate_score = FFT_SpecAnalyzer_Result.every_peak_mag_mv[base_index];

        for(i = 0U; i < detected_count &&
            candidate_count < FFT_SIGNAL_COMPONENT_COUNT; i++)
        {
            float32_t frequency_hz;
            float32_t expected_frequency_hz;
            float32_t difference;
            uint16_t harmonic_order;
            uint16_t selected;
            bool duplicate_order = false;

            if(i == base_index || !eligible[i]) continue;
            frequency_hz =
                FFT_SpecAnalyzer_Result.every_peak_freq_point[i] *
                FFT_SpecAnalyzer_Result.resolution_hz;
            harmonic_order = (uint16_t)(frequency_hz / base_frequency_hz + 0.5f);
            if(harmonic_order < 2U || harmonic_order > FFT_HARMONIC_ORDER_MAX) continue;

            expected_frequency_hz = base_frequency_hz * (float32_t)harmonic_order;
            difference = frequency_hz - expected_frequency_hz;
            if(difference < 0.0f) difference = -difference;
            if(difference > FFT_HARMONIC_FREQUENCY_TOLERANCE_HZ) continue;

            for(selected = 1U; selected < candidate_count; selected++)
            {
                if(candidate_orders[selected] == harmonic_order)
                {
                    duplicate_order = true;
                    break;
                }
            }
            if(duplicate_order) continue;

            candidate_indices[candidate_count] = i;
            candidate_orders[candidate_count] = harmonic_order;
            candidate_score += FFT_SpecAnalyzer_Result.every_peak_mag_mv[i];
            candidate_count++;
        }

        if(candidate_count > best_count ||
           (candidate_count == best_count && candidate_score > best_score))
        {
            best_count = candidate_count;
            best_score = candidate_score;
            for(i = 0U; i < candidate_count; i++)
            {
                best_indices[i] = candidate_indices[i];
                best_orders[i] = candidate_orders[i];
            }
        }
    }

    if(best_count == 0U)
    {
        FFT_SpecAnalyzer_Result.peak_count = 0U;
        FFT_SpecAnalyzer_Result.harmonic_count = 0U;
        FFT_SpecAnalyzer_Result.fundamental_freq_hz = 0.0f;
        return 0U;
    }

    detected_count = 0U;
    for(i = 0U; i < FFT_PEAK_COUNT &&
        detected_count < best_count; i++)
    {
        uint16_t selected;

        for(selected = 0U; selected < best_count; selected++)
        {
            if(best_indices[selected] == i)
            {
                float32_t frequency_hz = FFT_SnapFrequencyToGrid(
                    FFT_SpecAnalyzer_Result.every_peak_freq_point[i] *
                    FFT_SpecAnalyzer_Result.resolution_hz);

                output_bins[detected_count] = frequency_hz /
                                              FFT_SpecAnalyzer_Result.resolution_hz;
                output_magnitudes[detected_count] =
                    FFT_SpecAnalyzer_Result.every_peak_mag_mv[i];
                output_phases[detected_count] =
                    FFT_SpecAnalyzer_Result.every_peak_phase_rad[i];
                output_orders[detected_count] = best_orders[selected];
                detected_count++;
                break;
            }
        }
    }

    memset(FFT_SpecAnalyzer_Result.every_peak_freq_point, 0,
           sizeof(FFT_SpecAnalyzer_Result.every_peak_freq_point));
    memset(FFT_SpecAnalyzer_Result.every_peak_mag_mv, 0,
           sizeof(FFT_SpecAnalyzer_Result.every_peak_mag_mv));
    memset(FFT_SpecAnalyzer_Result.every_peak_phase_rad, 0,
           sizeof(FFT_SpecAnalyzer_Result.every_peak_phase_rad));
    memset(FFT_SpecAnalyzer_Result.every_peak_harmonic_order, 0,
           sizeof(FFT_SpecAnalyzer_Result.every_peak_harmonic_order));

    FFT_SpecAnalyzer_Result.fundamental_freq_hz = 0.0f;
    for(i = 0U; i < detected_count; i++)
    {
        FFT_SpecAnalyzer_Result.every_peak_freq_point[i] = output_bins[i];
        FFT_SpecAnalyzer_Result.every_peak_mag_mv[i] = output_magnitudes[i];
        FFT_SpecAnalyzer_Result.every_peak_phase_rad[i] = output_phases[i];
        FFT_SpecAnalyzer_Result.every_peak_harmonic_order[i] = output_orders[i];
        if(output_orders[i] == 1U)
        {
            FFT_SpecAnalyzer_Result.fundamental_freq_hz =
                output_bins[i] * FFT_SpecAnalyzer_Result.resolution_hz;
        }
    }

    FFT_SpecAnalyzer_Result.peak_count = detected_count;
    FFT_SpecAnalyzer_Result.harmonic_count =
        (detected_count > 0U) ? (detected_count - 1U) : 0U;
    return detected_count;
}

/* 仅使用最终确认的基波和谐波重新联合拟合幅值与相位 */
static bool FFT_RefitSelectedHarmonicComponents(const float32_t *samples,
                                               float32_t *dc_mv)
{
    float32_t fitted_bins[FFT_SIGNAL_COMPONENT_COUNT];
    float32_t fitted_magnitudes[FFT_SIGNAL_COMPONENT_COUNT];
    float32_t fitted_phases[FFT_SIGNAL_COMPONENT_COUNT];
    float32_t fitted_dc;
    float32_t fundamental_phase;
    float32_t weak_reference_correction = 0.0f;
    uint16_t peak;
    uint16_t sort_index;

    if(samples == NULL || dc_mv == NULL ||
       FFT_SpecAnalyzer_Result.peak_count == 0U ||
       FFT_SpecAnalyzer_Result.peak_count > FFT_SIGNAL_COMPONENT_COUNT ||
       FFT_FittedFundamentalBin <= 0.0f)
    {
        return false;
    }

    for(peak = 0U; peak < FFT_SpecAnalyzer_Result.peak_count; peak++)
    {
        fitted_bins[peak] = FFT_FittedFundamentalBin *
                            (float32_t)FFT_SpecAnalyzer_Result.every_peak_harmonic_order[peak];
    }

    if(!FFT_FitMultipleTones(samples,
                             fitted_bins,
                             FFT_SpecAnalyzer_Result.peak_count,
                             &fitted_dc,
                             fitted_magnitudes,
                             fitted_phases))
    {
        return false;
    }

    if(CurrentMeasurementMode == MEASUREMENT_MODE_CONVENTIONAL)
    {
        FFT_PhaseWindowSeed.count = FFT_SpecAnalyzer_Result.peak_count;
        FFT_PhaseWindowSeed.fundamental_hz =
            FFT_FittedFundamentalBin * FFT_SpecAnalyzer_Result.resolution_hz /
            FFT_FREQUENCY_CALIBRATION_FACTOR;
        for(peak = 0U; peak < FFT_PhaseWindowSeed.count; peak++)
        {
            FFT_PhaseWindowSeed.order[peak] =
                FFT_SpecAnalyzer_Result.every_peak_harmonic_order[peak];
            FFT_PhaseWindowSeed.magnitude_mv[peak] = fitted_magnitudes[peak];
        }
    }

    for(peak = 0U; peak < FFT_SpecAnalyzer_Result.peak_count; peak++)
    {
        FFT_SpecAnalyzer_Result.every_peak_freq_point[peak] =
            FFT_SpecAnalyzer_Result.fundamental_freq_hz *
            (float32_t)FFT_SpecAnalyzer_Result.every_peak_harmonic_order[peak] /
            FFT_SpecAnalyzer_Result.resolution_hz;
        FFT_SpecAnalyzer_Result.every_peak_mag_mv[peak] =
            fitted_magnitudes[peak] * FFT_GetVoltageMeasurementScale();
        if(CurrentMeasurementMode == MEASUREMENT_MODE_CONVENTIONAL)
        {
            float32_t frequency_hz =
                FFT_SpecAnalyzer_Result.every_peak_freq_point[peak] *
                FFT_SpecAnalyzer_Result.resolution_hz;
            float32_t calibration_factor =
                FFT_GetConventionalAmplitudeCalibrationFactor(
                    frequency_hz,
                    FFT_SpecAnalyzer_Result.every_peak_mag_mv[peak]);

            FFT_SpecAnalyzer_Result.every_peak_mag_mv[peak] *=
                calibration_factor;
        }
        else if(CurrentMeasurementMode == MEASUREMENT_MODE_ANTI_INTERFERENCE)
        {
            float32_t frequency_hz =
                FFT_SpecAnalyzer_Result.every_peak_freq_point[peak] *
                FFT_SpecAnalyzer_Result.resolution_hz;
            float32_t calibration_factor =
                FFT_GetAntiInterferenceAmplitudeCalibrationFactor(
                    frequency_hz,
                    FFT_SpecAnalyzer_Result.every_peak_mag_mv[peak]);

            FFT_SpecAnalyzer_Result.every_peak_mag_mv[peak] *=
                calibration_factor;
        }
        FFT_SpecAnalyzer_Result.every_peak_phase_rad[peak] = fitted_phases[peak];
        if(CurrentMeasurementMode == MEASUREMENT_MODE_CONVENTIONAL)
        {
            float32_t frequency_hz =
                FFT_SpecAnalyzer_Result.every_peak_freq_point[peak] *
                FFT_SpecAnalyzer_Result.resolution_hz;

            FFT_SpecAnalyzer_Result.every_peak_phase_rad[peak] -=
                FFT_GetConventionalPhaseCalibrationRad(frequency_hz);
        }
        else if(CurrentMeasurementMode == MEASUREMENT_MODE_ANTI_INTERFERENCE)
        {
            float32_t frequency_hz =
                FFT_SpecAnalyzer_Result.every_peak_freq_point[peak] *
                FFT_SpecAnalyzer_Result.resolution_hz;

            FFT_SpecAnalyzer_Result.every_peak_phase_rad[peak] -=
                FFT_GetAntiInterferencePhaseCalibrationRad(frequency_hz);
        }
    }
    for(peak = 0U; peak < FFT_SpecAnalyzer_Result.peak_count; peak++)
    {
        if(FFT_SpecAnalyzer_Result.every_peak_harmonic_order[peak] == 1U)
            break;
    }
    if(peak >= FFT_SpecAnalyzer_Result.peak_count) return false;
    fundamental_phase = FFT_SpecAnalyzer_Result.every_peak_phase_rad[peak];
    if(CurrentMeasurementMode == MEASUREMENT_MODE_CONVENTIONAL)
        weak_reference_correction = FFT_GetWeakFundamentalPhaseCorrectionRad(fitted_magnitudes[peak]);

    for(peak = 0U; peak < FFT_SpecAnalyzer_Result.peak_count; peak++)
    {
        uint16_t order = FFT_SpecAnalyzer_Result.every_peak_harmonic_order[peak];
        float32_t relative_phase = FFT_SpecAnalyzer_Result.every_peak_phase_rad[peak] -
                                   (float32_t)order * fundamental_phase;
        if(order > 1U)
            relative_phase -= (float32_t)order * weak_reference_correction;

        float32_t phase_deg = fmodf(relative_phase * (180.0f / FFT_PI), 360.0f);

        if(phase_deg < 0.0f) phase_deg += 360.0f;
        if(phase_deg >= 360.0f) phase_deg = 0.0f;
        FFT_SpecAnalyzer_Result.every_peak_phase_deg[peak] = phase_deg;
    }
    *dc_mv = fitted_dc;

    for(sort_index = 0U;
        sort_index + 1U < FFT_SpecAnalyzer_Result.peak_count;
        sort_index++)
    {
        uint16_t max_index = sort_index;
        uint16_t compare_index;

        for(compare_index = sort_index + 1U;
            compare_index < FFT_SpecAnalyzer_Result.peak_count;
            compare_index++)
        {
            if(FFT_SpecAnalyzer_Result.every_peak_mag_mv[compare_index] >
               FFT_SpecAnalyzer_Result.every_peak_mag_mv[max_index])
            {
                max_index = compare_index;
            }
        }

        if(max_index != sort_index)
        {
            float32_t swap_value;
            uint16_t swap_order;

            swap_value = FFT_SpecAnalyzer_Result.every_peak_mag_mv[sort_index];
            FFT_SpecAnalyzer_Result.every_peak_mag_mv[sort_index] =
                FFT_SpecAnalyzer_Result.every_peak_mag_mv[max_index];
            FFT_SpecAnalyzer_Result.every_peak_mag_mv[max_index] = swap_value;
            swap_value = FFT_SpecAnalyzer_Result.every_peak_freq_point[sort_index];
            FFT_SpecAnalyzer_Result.every_peak_freq_point[sort_index] =
                FFT_SpecAnalyzer_Result.every_peak_freq_point[max_index];
            FFT_SpecAnalyzer_Result.every_peak_freq_point[max_index] = swap_value;
            swap_value = FFT_SpecAnalyzer_Result.every_peak_phase_rad[sort_index];
            FFT_SpecAnalyzer_Result.every_peak_phase_rad[sort_index] =
                FFT_SpecAnalyzer_Result.every_peak_phase_rad[max_index];
            FFT_SpecAnalyzer_Result.every_peak_phase_rad[max_index] = swap_value;
            swap_value = FFT_SpecAnalyzer_Result.every_peak_phase_deg[sort_index];
            FFT_SpecAnalyzer_Result.every_peak_phase_deg[sort_index] =
                FFT_SpecAnalyzer_Result.every_peak_phase_deg[max_index];
            FFT_SpecAnalyzer_Result.every_peak_phase_deg[max_index] = swap_value;
            swap_order = FFT_SpecAnalyzer_Result.every_peak_harmonic_order[sort_index];
            FFT_SpecAnalyzer_Result.every_peak_harmonic_order[sort_index] =
                FFT_SpecAnalyzer_Result.every_peak_harmonic_order[max_index];
            FFT_SpecAnalyzer_Result.every_peak_harmonic_order[max_index] = swap_order;
        }
    }

    return true;
}

/* 只细化最终入选的基波,谐波频率由基波整数倍关系确定 */
static bool FFT_RefineSelectedFundamental(const float32_t *samples)
{
    float32_t refined_bin;
    float32_t refined_amplitude;
    float32_t refined_frequency_hz;
    float32_t best_frequency_score = 0.0f;
    uint16_t best_peak = FFT_SpecAnalyzer_Result.peak_count;
    uint16_t peak;

    if(samples == NULL || FFT_SpecAnalyzer_Result.peak_count == 0U ||
       FFT_SpecAnalyzer_Result.resolution_hz <= 0.0f)
    {
        return false;
    }

    for(peak = 0U; peak < FFT_SpecAnalyzer_Result.peak_count; peak++)
    {
        float32_t frequency_score =
            FFT_SpecAnalyzer_Result.every_peak_mag_mv[peak] *
            (float32_t)FFT_SpecAnalyzer_Result.every_peak_harmonic_order[peak];

        if(FFT_SpecAnalyzer_Result.every_peak_harmonic_order[peak] > 0U &&
           frequency_score > best_frequency_score)
        {
            best_frequency_score = frequency_score;
            best_peak = peak;
        }
    }
    if(best_peak >= FFT_SpecAnalyzer_Result.peak_count) return false;

    refined_bin = FFT_RefinePeakBin(
        samples,
        FFT_SpecAnalyzer_Result.every_peak_freq_point[best_peak],
        &refined_amplitude);
    FFT_FittedFundamentalBin = refined_bin /
        (float32_t)FFT_SpecAnalyzer_Result.every_peak_harmonic_order[best_peak];
    refined_frequency_hz = FFT_SnapFrequencyToGrid(
        FFT_FittedFundamentalBin * FFT_SpecAnalyzer_Result.resolution_hz);
    if(refined_frequency_hz < FFT_SIGNAL_FREQ_MIN_HZ ||
       refined_frequency_hz > FFT_SIGNAL_FREQ_MAX_HZ)
    {
        FFT_FittedFundamentalBin = 0.0f;
        return false;
    }

    FFT_SpecAnalyzer_Result.fundamental_freq_hz = refined_frequency_hz;
    return true;
}

static void FFT_EvaluateReconstructedSignal(float32_t theta,
                                            float32_t fundamental_phase,
                                            float32_t *value,
                                            float32_t *first_derivative,
                                            float32_t *second_derivative)
{
    float32_t signal_value = 0.0f;
    float32_t derivative_value = 0.0f;
    float32_t second_derivative_value = 0.0f;
    uint16_t peak;

    for(peak = 0U; peak < FFT_SpecAnalyzer_Result.peak_count; peak++)
    {
        float32_t harmonic_order =
            (float32_t)FFT_SpecAnalyzer_Result.every_peak_harmonic_order[peak];
        float32_t amplitude =
            FFT_SpecAnalyzer_Result.every_peak_mag_mv[peak];
        float32_t phase = harmonic_order * theta +
            FFT_SpecAnalyzer_Result.every_peak_phase_rad[peak] -
            harmonic_order * fundamental_phase;
        float32_t sine_value = arm_sin_f32(phase);

        signal_value += amplitude * sine_value;
        if(first_derivative != NULL || second_derivative != NULL)
        {
            float32_t cosine_value = arm_cos_f32(phase);

            derivative_value += amplitude * harmonic_order * cosine_value;
            second_derivative_value -= amplitude * harmonic_order *
                                       harmonic_order * sine_value;
        }
    }

    if(value != NULL) *value = signal_value;
    if(first_derivative != NULL) *first_derivative = derivative_value;
    if(second_derivative != NULL)
        *second_derivative = second_derivative_value;
}

static float32_t FFT_RefineReconstructedExtremum(uint16_t index,
                                                 float32_t fundamental_phase)
{
    float32_t grid_step = 2.0f * FFT_PI /
                          (float32_t)FFT_SIGNAL_RECONSTRUCTION_POINTS;
    float32_t theta = grid_step * (float32_t)index;
    float32_t value = FFT_ReconstructedWave_Buf[index];
    uint16_t iteration;

    for(iteration = 0U;
        iteration < FFT_RECONSTRUCTION_NEWTON_ITERATIONS;
        iteration++)
    {
        float32_t first_derivative;
        float32_t second_derivative;
        float32_t correction;

        FFT_EvaluateReconstructedSignal(theta,
                                        fundamental_phase,
                                        &value,
                                        &first_derivative,
                                        &second_derivative);
        if(fabsf(second_derivative) <= 0.000001f) break;
        correction = first_derivative / second_derivative;
        if(correction > grid_step) correction = grid_step;
        if(correction < -grid_step) correction = -grid_step;
        theta -= correction;
        if(theta < 0.0f) theta += 2.0f * FFT_PI;
        if(theta >= 2.0f * FFT_PI) theta -= 2.0f * FFT_PI;
        if(fabsf(correction) <= 0.0000001f) break;
    }

    FFT_EvaluateReconstructedSignal(theta,
                                    fundamental_phase,
                                    &value,
                                    NULL,
                                    NULL);
    return value;
}

static bool FFT_ReconstructSignalMeasurements(float32_t *peak_to_peak_mv,
                                              float32_t *true_rms_mv)
{
    float32_t minimum = 0.0f;
    float32_t maximum = 0.0f;
    float32_t rms_square_sum = 0.0f;
    float32_t fundamental_phase = 0.0f;
    uint16_t point;
    uint16_t peak;
    uint16_t minimum_index = 0U;
    uint16_t maximum_index = 0U;
    bool fundamental_found = false;

    if(peak_to_peak_mv == NULL || true_rms_mv == NULL ||
       FFT_SpecAnalyzer_Result.peak_count == 0U ||
       FFT_SpecAnalyzer_Result.fundamental_freq_hz <= 0.0f)
    {
        return false;
    }

    for(peak = 0U; peak < FFT_SpecAnalyzer_Result.peak_count; peak++)
    {
        float32_t amplitude =
            FFT_SpecAnalyzer_Result.every_peak_mag_mv[peak];

        rms_square_sum += 0.5f * amplitude * amplitude;
        if(FFT_SpecAnalyzer_Result.every_peak_harmonic_order[peak] == 1U)
        {
            fundamental_phase =
                FFT_SpecAnalyzer_Result.every_peak_phase_rad[peak];
            fundamental_found = true;
        }
    }
    if(!fundamental_found) return false;

    for(point = 0U; point < FFT_SIGNAL_RECONSTRUCTION_POINTS; point++)
    {
        float32_t theta = 2.0f * FFT_PI * (float32_t)point /
                          (float32_t)FFT_SIGNAL_RECONSTRUCTION_POINTS;
        float32_t sample;

        FFT_EvaluateReconstructedSignal(theta,
                                        fundamental_phase,
                                        &sample,
                                        NULL,
                                        NULL);
        FFT_ReconstructedWave_Buf[point] = sample;
        if(point == 0U || sample < minimum)
        {
            minimum = sample;
            minimum_index = point;
        }
        if(point == 0U || sample > maximum)
        {
            maximum = sample;
            maximum_index = point;
        }
    }

    minimum = FFT_RefineReconstructedExtremum(minimum_index,
                                              fundamental_phase);
    maximum = FFT_RefineReconstructedExtremum(maximum_index,
                                              fundamental_phase);
    *peak_to_peak_mv = maximum - minimum;
    if(CurrentMeasurementMode == MEASUREMENT_MODE_ANTI_INTERFERENCE)
    {
        *peak_to_peak_mv *=
            FFT_GetAntiInterferencePeakToPeakCalibrationFactor();
    }
    (void)arm_sqrt_f32(rms_square_sum, true_rms_mv);
    return true;
}

static void FFT_CalculateTimeDomainFallback(const float32_t *samples,
                                            float32_t time_dc_mv)
{
    float32_t minimum;
    float32_t maximum;
    float32_t square_sum = 0.0f;
    float32_t voltage_scale = FFT_GetVoltageMeasurementScale();
    uint16_t i;

    if(samples == NULL) return;
    minimum = samples[0];
    maximum = samples[0];
    for(i = 0U; i < FFT_LEN; i++)
    {
        float32_t ac_value = samples[i] - time_dc_mv;

        if(samples[i] < minimum) minimum = samples[i];
        if(samples[i] > maximum) maximum = samples[i];
        square_sum += ac_value * ac_value;
    }

    FFT_SpecAnalyzer_Result.peak_to_peak_mv =
        (maximum - minimum) * voltage_scale;
    (void)arm_sqrt_f32(square_sum / (float32_t)FFT_LEN,
                       &FFT_SpecAnalyzer_Result.true_rms_mv);
    FFT_SpecAnalyzer_Result.true_rms_mv *= voltage_scale;
}

static void FFT_CalculateSignalMeasurements(const float32_t *samples,
                                            float32_t time_dc_mv,
                                            bool fitted_measurements_valid)
{
    FFT_SpecAnalyzer_Result.peak_to_peak_mv = 0.0f;
    FFT_SpecAnalyzer_Result.true_rms_mv = 0.0f;
    if(samples == NULL) return;

    if(!fitted_measurements_valid ||
       !FFT_ReconstructSignalMeasurements(
            &FFT_SpecAnalyzer_Result.peak_to_peak_mv,
            &FFT_SpecAnalyzer_Result.true_rms_mv))
    {
        FFT_CalculateTimeDomainFallback(samples, time_dc_mv);
    }
}

static float32_t FFT_ResultMedian_Process(FFT_ResultMedianState_t *state,
                                          float32_t value)
{
    float32_t sorted[FFT_RESULT_MEDIAN_COUNT];
    uint16_t i;

    state->value[state->index] = value;
    state->index = (uint16_t)((state->index + 1U) %
                              FFT_RESULT_MEDIAN_COUNT);
    if(state->count < FFT_RESULT_MEDIAN_COUNT) state->count++;

    memcpy(sorted, state->value, state->count * sizeof(float32_t));
    for(i = 1U; i < state->count; i++)
    {
        float32_t sorted_value = sorted[i];
        uint16_t position = i;

        while(position > 0U && sorted[position - 1U] > sorted_value)
        {
            sorted[position] = sorted[position - 1U];
            position--;
        }
        sorted[position] = sorted_value;
    }

    if((state->count & 1U) != 0U)
        return sorted[state->count / 2U];
    return 0.5f * (sorted[state->count / 2U - 1U] +
                   sorted[state->count / 2U]);
}

static void FFT_ResultAverage_Process(fft_result_t *result)
{
    float32_t average_frequency_hz;
    float32_t frequency_difference_hz;
    bool harmonic_present[FFT_HARMONIC_ORDER_MAX + 1U] = {false};
    uint16_t index;
    uint16_t peak;
    uint16_t harmonic_order;
    bool reset_average = false;

    if(result == NULL) return;
    if(result->fundamental_freq_hz <= 0.0f)
    {
        memset(&FFT_ResultAverageState, 0, sizeof(FFT_ResultAverageState));
        return;
    }

    if(FFT_ResultAverageState.count > 0U)
    {
        average_frequency_hz =
            FFT_ResultAverageState.frequency_sum /
            (float32_t)FFT_ResultAverageState.count;
        frequency_difference_hz = result->fundamental_freq_hz -
                                  average_frequency_hz;
        if(frequency_difference_hz < 0.0f)
            frequency_difference_hz = -frequency_difference_hz;
        if(frequency_difference_hz >
           average_frequency_hz * FFT_RESULT_FREQUENCY_RESET_RATIO)
        {
            reset_average = true;
        }

        if(reset_average)
            memset(&FFT_ResultAverageState, 0, sizeof(FFT_ResultAverageState));
    }

    index = FFT_ResultAverageState.index;
    result->peak_to_peak_mv = FFT_ResultMedian_Process(
        &FFT_ResultAverageState.peak_to_peak_median,
        result->peak_to_peak_mv);
    result->true_rms_mv = FFT_ResultMedian_Process(
        &FFT_ResultAverageState.true_rms_median,
        result->true_rms_mv);
    if(FFT_ResultAverageState.count >= FFT_RESULT_AVERAGE_COUNT)
    {
        FFT_ResultAverageState.frequency_sum -=
            FFT_ResultAverageState.frequency_hz[index];
        FFT_ResultAverageState.peak_to_peak_sum -=
            FFT_ResultAverageState.peak_to_peak_mv[index];
        FFT_ResultAverageState.true_rms_sum -=
            FFT_ResultAverageState.true_rms_mv[index];
    }
    else
    {
        FFT_ResultAverageState.count++;
    }

    FFT_ResultAverageState.frequency_hz[index] =
        result->fundamental_freq_hz;
    FFT_ResultAverageState.peak_to_peak_mv[index] =
        result->peak_to_peak_mv;
    FFT_ResultAverageState.true_rms_mv[index] =
        result->true_rms_mv;
    FFT_ResultAverageState.frequency_sum += result->fundamental_freq_hz;
    FFT_ResultAverageState.peak_to_peak_sum += result->peak_to_peak_mv;
    FFT_ResultAverageState.true_rms_sum += result->true_rms_mv;
    FFT_ResultAverageState.index =
        (uint16_t)((index + 1U) % FFT_RESULT_AVERAGE_COUNT);

    result->fundamental_freq_hz =
        FFT_ResultAverageState.frequency_sum /
        (float32_t)FFT_ResultAverageState.count;
    result->peak_to_peak_mv =
        FFT_ResultAverageState.peak_to_peak_sum /
        (float32_t)FFT_ResultAverageState.count;
    result->true_rms_mv =
        FFT_ResultAverageState.true_rms_sum /
        (float32_t)FFT_ResultAverageState.count;

    for(peak = 0U; peak < result->peak_count; peak++)
    {
        uint16_t harmonic_index;
        uint16_t harmonic_count;

        harmonic_order = result->every_peak_harmonic_order[peak];
        if(harmonic_order == 0U ||
           harmonic_order > FFT_HARMONIC_ORDER_MAX)
        {
            continue;
        }
        harmonic_present[harmonic_order] = true;
        result->every_peak_mag_mv[peak] = FFT_ResultMedian_Process(
            &FFT_ResultAverageState.harmonic_median[harmonic_order],
            result->every_peak_mag_mv[peak]);
        harmonic_index =
            FFT_ResultAverageState.harmonic_index[harmonic_order];
        harmonic_count =
            FFT_ResultAverageState.harmonic_count[harmonic_order];
        if(harmonic_count >= FFT_RESULT_AVERAGE_COUNT)
        {
            FFT_ResultAverageState.harmonic_magnitude_sum[harmonic_order] -=
                FFT_ResultAverageState
                    .harmonic_magnitude_mv[harmonic_order][harmonic_index];
        }
        else
        {
            harmonic_count++;
            FFT_ResultAverageState.harmonic_count[harmonic_order] =
                harmonic_count;
        }

        FFT_ResultAverageState
            .harmonic_magnitude_mv[harmonic_order][harmonic_index] =
                result->every_peak_mag_mv[peak];
        FFT_ResultAverageState.harmonic_magnitude_sum[harmonic_order] +=
            result->every_peak_mag_mv[peak];
        FFT_ResultAverageState.harmonic_index[harmonic_order] =
            (uint16_t)((harmonic_index + 1U) % FFT_RESULT_AVERAGE_COUNT);
        result->every_peak_mag_mv[peak] =
            FFT_ResultAverageState.harmonic_magnitude_sum[harmonic_order] /
            (float32_t)harmonic_count;
    }

    for(harmonic_order = 1U;
        harmonic_order <= FFT_HARMONIC_ORDER_MAX;
        harmonic_order++)
    {
        if(!harmonic_present[harmonic_order] &&
           FFT_ResultAverageState.harmonic_count[harmonic_order] > 0U)
        {
            memset(FFT_ResultAverageState
                       .harmonic_magnitude_mv[harmonic_order],
                   0,
                   sizeof(FFT_ResultAverageState
                              .harmonic_magnitude_mv[harmonic_order]));
            FFT_ResultAverageState.harmonic_magnitude_sum[harmonic_order] =
                0.0f;
            FFT_ResultAverageState.harmonic_index[harmonic_order] = 0U;
            FFT_ResultAverageState.harmonic_count[harmonic_order] = 0U;
            memset(&FFT_ResultAverageState.harmonic_median[harmonic_order],
                   0,
                   sizeof(FFT_ResultAverageState.harmonic_median[harmonic_order]));
        }
    }

    if(result->peak_count > 0U)
        result->main_peak_mag_mv = result->every_peak_mag_mv[0];
}

static bool FFT_GetWindow(FFT_Windows_Type_t window_type,
                          const float32_t **window,
                          float32_t *window_sum)
{
    if((uint32_t)window_type >= (uint32_t)FFT_WINDOW_COUNT || window == NULL) return false;

    switch(window_type)
    {
        case FFT_WINDOW_HANN:
            *window = FFT_Hann_Window;
            break;
        case FFT_WINDOW_HAMMING:
            *window = FFT_Hamming_Window;
            break;
        case FFT_WINDOW_FLAT_TOP:
            *window = FFT_FlatTop_Window;
            break;
        default:
            *window = NULL;
            break;
    }
    if(window_sum != NULL) *window_sum = FFT_Window_Sums[window_type];
    return FFT_Window_Sums[window_type] != 0.0f;
}

/* FFT 初始化:初始化 RFFT 实例并清空所有公开结果 */
void FFT_Init(void)
{
    FFT_RFFT_Ready = (arm_rfft_fast_init_f32(&FFT_RFFT_Instance, FFT_LEN) == ARM_MATH_SUCCESS);

    memset(&FFT_SpecAnalyzer_Result, 0, sizeof(FFT_SpecAnalyzer_Result));
    memset(&FFT_CalibrationFrameResult, 0, sizeof(FFT_CalibrationFrameResult));
    memset(&FFT_ResultAverageState, 0, sizeof(FFT_ResultAverageState));
    memset(&FFT_Input_Workspace, 0, sizeof(FFT_Input_Workspace));
    memset(&FFT_Calculate_Workspace, 0, sizeof(FFT_Calculate_Workspace));
    memset(FFT_FreqSpec_Buf, 0, sizeof(FFT_FreqSpec_Buf));
    memset(FFT_MagSpec_Buf, 0, sizeof(FFT_MagSpec_Buf));
    memset(FFT_PhaseSpec_Buf, 0, sizeof(FFT_PhaseSpec_Buf));
    memset(IFFT_Buf, 0, sizeof(IFFT_Buf));
    memset(FFT_ReconstructedWave_Buf, 0, sizeof(FFT_ReconstructedWave_Buf));
    FFT_CalibrationPrintDivider = 0U;
    FFT_PhaseWindow_Init();
}

void FFT_ResultAverage_Reset(void)
{
    memset(&FFT_ResultAverageState, 0, sizeof(FFT_ResultAverageState));
    FFT_CalibrationPrintDivider = 0U;
    FFT_PhaseWindow_Reset();
}

/* 计算 FFT_LEN 个时域点的平均值,即输入直流分量(mV) */
static float32_t FFT_CalculateDC(const float32_t *input_data)
{
    float32_t dc_mv = 0.0f;
    uint16_t i;

    for(i = 0U; i < FFT_LEN; i++) dc_mv += input_data[i];
    return dc_mv / FFT_LEN;
}

/* 从 CMSIS RFFT 打包频谱计算 0~Fs/2 单边峰值幅值谱
   packed[0] 为直流,packed[1] 为 Nyquist,其余频点按 Re/Im 交错保存 */
static void FFT_CalculatePackedMagSpectrum(const float32_t *packed_data,
                                           float32_t dc_mv,
                                           float32_t coefficient_sum)
{
    float32_t amplitude_scale;
    uint16_t i;

    amplitude_scale = 2.0f / coefficient_sum;
    FFT_MagSpec_Buf[0] = dc_mv;                              // 0号频点直接保存时域平均值
    for(i = 1U; i < FFT_LEN / 2U; i++)
    {
        float32_t real = packed_data[FFT_RFFT_REAL_INDEX(i)];
        float32_t imag = packed_data[FFT_RFFT_IMAG_INDEX(i)];
        float32_t magnitude;

        arm_sqrt_f32(real * real + imag * imag, &magnitude);
        FFT_MagSpec_Buf[i] = magnitude * amplitude_scale;
    }
    FFT_MagSpec_Buf[FFT_LEN / 2U] =
        fabsf(packed_data[FFT_RFFT_NYQUIST_INDEX]) / coefficient_sum;
}

/* 按传入的窗函数计算单边幅值谱 */
static void FFT_CalculateMagSpectrum(const float32_t *input_data,
                                     float32_t dc_mv,
                                     const float32_t *window,
                                     float32_t coefficient_sum)
{
    uint16_t i;

    for(i = 0U; i < FFT_LEN; i++)
    {
        float32_t window_coefficient = (window != NULL) ? window[i] : 1.0f;

        FFT_RFFT_Work_Buf[i] = (input_data[i] - dc_mv) * window_coefficient;
    }

    /* 输入工作区的数据已经完整复制到 RFFT 临时区,可复用为打包频谱输出 */
    arm_rfft_fast_f32(&FFT_RFFT_Instance, FFT_RFFT_Work_Buf, FFT_Input_Workspace, 0U);
    FFT_CalculatePackedMagSpectrum(FFT_Input_Workspace, dc_mv, coefficient_sum);
}

/* 完整频谱与测频结果处理,本函数不加窗
   input_data:FFT_LEN 个 float32_t 时域毫伏数据
   sample_rate_hz:当前输入帧的实际采样率
   RFFT 打包输出不加窗且保留直流,保证未修改频谱时 IFFT 可以重建原时域数据 */
bool FFT_FreqSpec_Process(const float32_t *input_data, uint32_t sample_rate_hz)
{
    float32_t dc_mv;
    float32_t time_dc_mv;
    bool fitted_measurements_valid = false;
    uint16_t i;
    uint16_t selected_count = 0U;
    uint16_t exclusion_radius;
    uint16_t first_signal_bin;
    uint16_t last_signal_bin;

    FFT_SpecAnalyzer_Result.valid = false;
    FFT_FittedFundamentalBin = 0.0f;
    FFT_PhaseWindowSeed.count = 0U;

    /* 输入数据为空或采样率为零直接返回,本函数不依赖窗系数 */
    if ((input_data == NULL) || (sample_rate_hz == 0U) || !FFT_RFFT_Ready) return false;

    /* 先复制到内部输入缓冲区,后续运算不再依赖调用者数组的生命周期 */
    memcpy(FFT_FreqSpec_Input_Buf, input_data, sizeof(FFT_FreqSpec_Input_Buf));
    dc_mv = FFT_CalculateDC(FFT_FreqSpec_Input_Buf);
    time_dc_mv = dc_mv;
    FFT_SpecAnalyzer_Result.sample_rate_hz =
        (float32_t)sample_rate_hz * FFT_FREQUENCY_CALIBRATION_FACTOR;
    FFT_SpecAnalyzer_Result.resolution_hz =
        FFT_SpecAnalyzer_Result.sample_rate_hz / FFT_LEN;

    /* RFFT 会修改输入,先复制到临时区并保留原时域输入供后续频率细化和联合拟合 */
    memcpy(FFT_RFFT_Work_Buf, FFT_FreqSpec_Input_Buf, sizeof(FFT_RFFT_Work_Buf));
    arm_rfft_fast_f32(&FFT_RFFT_Instance, FFT_RFFT_Work_Buf,
                      FFT_FreqSpec_Buf, 0U);

    /* 不加窗时直流只占0号频点,可直接由同一次RFFT结果计算测频幅值谱 */
    FFT_CalculatePackedMagSpectrum(FFT_FreqSpec_Buf, dc_mv, (float32_t)FFT_LEN);

    /* 汉宁窗幅值谱只用于抑制强谐波旁瓣对弱基波峰值检测的影响 */
    for(i = 0U; i < FFT_LEN; i++)
    {
        FFT_RFFT_Work_Buf[i] = (FFT_FreqSpec_Input_Buf[i] - dc_mv) *
                               FFT_Hann_Window[i];
    }
    arm_rfft_fast_f32(&FFT_RFFT_Instance, FFT_RFFT_Work_Buf,
                      IFFT_Buf, 0U);
    FFT_CalculatePackedMagSpectrum(IFFT_Buf, dc_mv,
                                   FFT_Window_Sums[FFT_WINDOW_HANN]);

    /* 从单边幅值谱中选峰,再用抛物线插值、黄金分割和联合拟合细化结果 */
    memset(FFT_SpecAnalyzer_Result.every_peak_freq_point, 0, sizeof(FFT_SpecAnalyzer_Result.every_peak_freq_point));
    memset(FFT_SpecAnalyzer_Result.every_peak_mag_mv, 0, sizeof(FFT_SpecAnalyzer_Result.every_peak_mag_mv));
    memset(FFT_SpecAnalyzer_Result.every_peak_phase_rad, 0, sizeof(FFT_SpecAnalyzer_Result.every_peak_phase_rad));
    memset(FFT_SpecAnalyzer_Result.every_peak_phase_deg, 0, sizeof(FFT_SpecAnalyzer_Result.every_peak_phase_deg));
    memset(FFT_SpecAnalyzer_Result.every_peak_harmonic_order, 0, sizeof(FFT_SpecAnalyzer_Result.every_peak_harmonic_order));
    FFT_SpecAnalyzer_Result.harmonic_count = 0U;
    exclusion_radius = FFT_GetPeakExclusionRadius();
    first_signal_bin = (uint16_t)(FFT_PEAK_SEARCH_FREQ_MIN_HZ /
                                  FFT_SpecAnalyzer_Result.resolution_hz);
    while((float32_t)first_signal_bin * FFT_SpecAnalyzer_Result.resolution_hz <
          FFT_PEAK_SEARCH_FREQ_MIN_HZ)
    {
        first_signal_bin++;
    }
    if(first_signal_bin < 1U) first_signal_bin = 1U;
    last_signal_bin = (uint16_t)(FFT_PEAK_SEARCH_FREQ_MAX_HZ /
                                 FFT_SpecAnalyzer_Result.resolution_hz);
    if(last_signal_bin >= FFT_LEN / 2U)
        last_signal_bin = FFT_LEN / 2U - 1U;

    while (selected_count < FFT_PEAK_COUNT)
    {
        float32_t best_magnitude = 0.0f;
        uint16_t best_bin = 0U;

        for (i = first_signal_bin; i <= last_signal_bin; i++)
        {
            if (FFT_IsLocalPeak(i) &&
                !FFT_IsPeakSuppressed(i, FFT_SpecAnalyzer_Result.every_peak_freq_point, selected_count, exclusion_radius) &&
                (FFT_MagSpec_Buf[i] > best_magnitude))
            {
                best_magnitude = FFT_MagSpec_Buf[i];
                best_bin = i;
            }
        }

        if (best_bin == 0U) break;

        FFT_SpecAnalyzer_Result.every_peak_freq_point[selected_count] =
            (float32_t)best_bin + FFT_GetParabolicOffset(best_bin);
        FFT_SpecAnalyzer_Result.every_peak_mag_mv[selected_count] =
            best_magnitude * FFT_50OhmCalibrationFactor *
            FFT_VPP_CALIBRATION_FACTOR;
        selected_count++;
    }

    /* 保存本帧 FFT 结果 */ 
    selected_count = FFT_SelectHarmonicComponents(selected_count);
    if(selected_count > 0U)
    {
        (void)FFT_RefineSelectedFundamental(FFT_FreqSpec_Input_Buf);
        fitted_measurements_valid = FFT_RefitSelectedHarmonicComponents(
            FFT_FreqSpec_Input_Buf,
            &dc_mv);
    }
    FFT_SpecAnalyzer_Result.dc_mv = dc_mv;
    if (selected_count > 0U)
    {
        FFT_SpecAnalyzer_Result.main_peak_freq_point = (uint16_t)(FFT_SpecAnalyzer_Result.every_peak_freq_point[0] + 0.5f);
        FFT_SpecAnalyzer_Result.main_peak_freq_hz = FFT_SpecAnalyzer_Result.every_peak_freq_point[0] * FFT_SpecAnalyzer_Result.resolution_hz;
        FFT_SpecAnalyzer_Result.main_peak_mag_mv = FFT_SpecAnalyzer_Result.every_peak_mag_mv[0];
    }
    else
    {
        FFT_SpecAnalyzer_Result.main_peak_freq_point = 0U;
        FFT_SpecAnalyzer_Result.main_peak_freq_hz = 0.0f;
        FFT_SpecAnalyzer_Result.main_peak_mag_mv = 0.0f;
    }
    FFT_CalculateSignalMeasurements(FFT_FreqSpec_Input_Buf,
                                    time_dc_mv,
                                    fitted_measurements_valid);
    FFT_SpecAnalyzer_Result.valid =
        selected_count > 0U && fitted_measurements_valid;
    FFT_CalibrationFrameResult = FFT_SpecAnalyzer_Result;
    FFT_ResultAverage_Process(&FFT_SpecAnalyzer_Result);

    return true;
}

/* 独立幅值谱接口:复制 FFT_LEN 个时域点并按传入的窗类型计算单边幅值谱 */
bool FFT_MagSpec_Process(const float32_t *input_data,
                         FFT_Windows_Type_t window_type)
{
    const float32_t *window;
    float32_t window_sum;
    float32_t dc_mv;

    if(input_data == NULL || !FFT_RFFT_Ready ||
       !FFT_GetWindow(window_type, &window, &window_sum)) return false;
    memcpy(FFT_MagSpec_Input_Buf, input_data, sizeof(FFT_MagSpec_Input_Buf));
    dc_mv = FFT_CalculateDC(FFT_MagSpec_Input_Buf);
    FFT_CalculateMagSpectrum(FFT_MagSpec_Input_Buf, dc_mv, window, window_sum);
    return true;
}

/* 独立相位谱接口:去直流并按传入的窗类型处理,用 atan2(Im,Re) 得到 [-PI,PI] 相位 */
bool FFT_PhaseSpec_Process(const float32_t *input_data,
                           FFT_Windows_Type_t window_type)
{
    const float32_t *window;
    float32_t dc_mv;
    uint16_t i;

    if(input_data == NULL || !FFT_RFFT_Ready ||
       !FFT_GetWindow(window_type, &window, NULL)) return false;
    memcpy(FFT_PhaseSpec_Input_Buf, input_data, sizeof(FFT_PhaseSpec_Input_Buf));
    dc_mv = FFT_CalculateDC(FFT_PhaseSpec_Input_Buf);

    for(i = 0U; i < FFT_LEN; i++)
    {
        float32_t window_coefficient = (window != NULL) ? window[i] : 1.0f;
        FFT_RFFT_Work_Buf[i] = (FFT_PhaseSpec_Input_Buf[i] - dc_mv) * window_coefficient;
    }
    arm_rfft_fast_f32(&FFT_RFFT_Instance, FFT_RFFT_Work_Buf,
                      FFT_PhaseSpec_Input_Buf, 0U);

    FFT_PhaseSpec_Buf[0] = 0.0f;                            // 去直流后不保留直流相位
    for(i = 1U; i < FFT_LEN / 2U; i++)
    {
        FFT_PhaseSpec_Buf[i] = atan2f(
            FFT_PhaseSpec_Input_Buf[FFT_RFFT_IMAG_INDEX(i)],
            FFT_PhaseSpec_Input_Buf[FFT_RFFT_REAL_INDEX(i)]);
    }
    FFT_PhaseSpec_Buf[FFT_LEN / 2U] =
        (FFT_PhaseSpec_Input_Buf[FFT_RFFT_NYQUIST_INDEX] >= 0.0f) ? 0.0f : FFT_PI;
    return true;
}

/* IFFT 输入必须是 FFT_LEN 个 CMSIS RFFT 正频率打包数据
   负频率共轭半边由实数 IFFT 自动恢复,输出固定为实数时域数据 */
bool IFFT_Process(const float32_t *input_data)
{
    if(input_data == NULL || !FFT_RFFT_Ready) return false;
    /* CMSIS RFFT 会修改输入,因此先复制到内部共享工作区 */
    memcpy(IFFT_Input_Buf, input_data, sizeof(IFFT_Input_Buf));
    arm_rfft_fast_f32(&FFT_RFFT_Instance, IFFT_Input_Buf, IFFT_Buf, 1U);
    return true;
}

void FFT_Result_Print(const fft_result_t *result)
{
    char text[160];
    int length;
    uint16_t peak;
    uint16_t harmonic_order;
    uint16_t offset = 0U;

    if(result == NULL || !result->valid) return;

    length = snprintf(text, sizeof(text),
                      "f=%.3fKHz, Vpp=%.3fmV, Vrms=%.3fmV\r\n",
                      (double)result->fundamental_freq_hz / 1000.0f,
                      (double)result->peak_to_peak_mv,
                      (double)result->true_rms_mv);
    if(length <= 0) return;
    if(length >= (int)sizeof(text)) length = sizeof(text) - 1U;
    (void)HAL_UART_Transmit(&huart1, (uint8_t *)text,
                            (uint16_t)length, 100U);

    for(harmonic_order = 1U;
        harmonic_order <= FFT_HARMONIC_ORDER_MAX;
        harmonic_order++)
    {
        for(peak = 0U; peak < result->peak_count; peak++)
        {
            if(result->every_peak_harmonic_order[peak] == harmonic_order)
                break;
        }

        if(peak >= result->peak_count) continue;
        length = snprintf(&text[offset], sizeof(text) - offset,
                          "%sH%u=%.3fKHz, A%u=%.3fmV",
                          (offset > 0U) ? "; " : "",
                          (unsigned int)harmonic_order,
                          (double)(result->every_peak_freq_point[peak] *
                                   result->resolution_hz) / 1000.0f,
                          (unsigned int)harmonic_order,
                          (double)result->every_peak_mag_mv[peak]);
        if(length <= 0) continue;
        if(length >= (int)(sizeof(text) - offset))
        {
            offset = sizeof(text) - 1U;
            break;
        }
        offset = (uint16_t)(offset + length);
    }

    if(offset > 0U)
    {
        if(offset + 2U < sizeof(text))
        {
            text[offset++] = '\r';
            text[offset++] = '\n';
            text[offset] = '\0';
        }
        (void)HAL_UART_Transmit(&huart1, (uint8_t *)text,
                                offset, 100U);
    }
}

/* 常规模式校准发送接口
   CAL字段依次为帧号、采样率、模式、电压倍率、总缩放系数、有效标志、峰数量、
   基频、缩放前Upp/Urms、单帧Upp/Urms、平均Upp/Urms、直流分量、
   三组谐波阶次/频率/校准幅值/相位以及ADC原始范围和异常计数 */
void FFT_Calibration_Print(const float32_t *samples,
                           uint32_t block_sequence)
{
#if USART1_TX_DEBUG_ENABLE
    float32_t minimum = 3300.0f;
    float32_t maximum = 0.0f;
    float32_t sum = 0.0f;
    float32_t voltage_scale;
    float32_t inverse_voltage_scale;
    uint32_t saturated_count = 0U;
    uint16_t sample_index;
    uint16_t peak;
    uint16_t offset;
    int length;

    if(samples == NULL ||
       CurrentMeasurementMode != MEASUREMENT_MODE_CONVENTIONAL)
    {
        return;
    }

    /* 每个验证边界输出一条原有格式的单帧 CAL。 */
    if(!FFT_PhaseWindow_IsVerifying() &&
       ++FFT_CalibrationPrintDivider < FFT_CALIBRATION_PRINT_DECIMATION)
    {
        return;
    }
    FFT_CalibrationPrintDivider = 0U;

    for(sample_index = 0U; sample_index < FFT_LEN; sample_index++)
    {
        float32_t sample = samples[sample_index];

        if(sample < minimum) minimum = sample;
        if(sample > maximum) maximum = sample;
        if(sample <= 2.0f || sample >= 3298.0f) saturated_count++;
        sum += sample;
    }

    voltage_scale = FFT_GetVoltageMeasurementScale();
    inverse_voltage_scale =
        (voltage_scale != 0.0f) ? (1.0f / voltage_scale) : 0.0f;
    length = snprintf(
        FFT_CalibrationPrintText,
        sizeof(FFT_CalibrationPrintText),
        "CAL,1,%lu,%lu,%u,%.6f,%.6f,%u,%u,"
        "%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f",
        (unsigned long)block_sequence,
        (unsigned long)FFT_CalibrationFrameResult.sample_rate_hz,
        (unsigned int)CurrentMeasurementMode,
        (double)FFT_50OhmCalibrationFactor,
        (double)voltage_scale,
        (unsigned int)FFT_CalibrationFrameResult.valid,
        (unsigned int)FFT_CalibrationFrameResult.peak_count,
        (double)FFT_CalibrationFrameResult.fundamental_freq_hz,
        (double)(FFT_CalibrationFrameResult.peak_to_peak_mv *
                 inverse_voltage_scale),
        (double)(FFT_CalibrationFrameResult.true_rms_mv *
                 inverse_voltage_scale),
        (double)FFT_CalibrationFrameResult.peak_to_peak_mv,
        (double)FFT_CalibrationFrameResult.true_rms_mv,
        (double)FFT_SpecAnalyzer_Result.peak_to_peak_mv,
        (double)FFT_SpecAnalyzer_Result.true_rms_mv,
        (double)FFT_CalibrationFrameResult.dc_mv);
    if(length <= 0) return;
    if(length >= (int)sizeof(FFT_CalibrationPrintText))
        length = sizeof(FFT_CalibrationPrintText) - 1U;
    offset = (uint16_t)length;

    for(peak = 0U; peak < FFT_SIGNAL_COMPONENT_COUNT; peak++)
    {
        uint16_t harmonic_order = 0U;
        float32_t frequency_hz = 0.0f;
        float32_t magnitude_mv = 0.0f;
        float32_t phase_rad = 0.0f;

        if(peak < FFT_CalibrationFrameResult.peak_count)
        {
            harmonic_order =
                FFT_CalibrationFrameResult.every_peak_harmonic_order[peak];
            frequency_hz =
                FFT_CalibrationFrameResult.every_peak_freq_point[peak] *
                FFT_CalibrationFrameResult.resolution_hz;
            magnitude_mv =
                FFT_CalibrationFrameResult.every_peak_mag_mv[peak];
            phase_rad =
                FFT_CalibrationFrameResult.every_peak_phase_rad[peak];
        }

        length = snprintf(
            &FFT_CalibrationPrintText[offset],
            sizeof(FFT_CalibrationPrintText) - offset,
            ",%u,%.3f,%.3f,%.6f",
            (unsigned int)harmonic_order,
            (double)frequency_hz,
            (double)magnitude_mv,
            (double)phase_rad);
        if(length <= 0) return;
        if(length >= (int)(sizeof(FFT_CalibrationPrintText) - offset))
        {
            offset = sizeof(FFT_CalibrationPrintText) - 1U;
            break;
        }
        offset = (uint16_t)(offset + length);
    }

    if(offset >= sizeof(FFT_CalibrationPrintText) - 1U) return;
    length = snprintf(
        &FFT_CalibrationPrintText[offset],
        sizeof(FFT_CalibrationPrintText) - offset,
        ",%.3f,%.3f,%.3f,%lu,%lu,%lu,%.3f\r\n",
        (double)minimum,
        (double)maximum,
        (double)(sum / (float32_t)FFT_LEN),
        (unsigned long)saturated_count,
        (unsigned long)ADCs_DMA_OverrunCount,
        (unsigned long)ADCs_ErrorCode,
        (double)(FFT_FittedFundamentalBin *
                 FFT_CalibrationFrameResult.resolution_hz));
    if(length <= 0) return;
    if(length >= (int)(sizeof(FFT_CalibrationPrintText) - offset))
        length = sizeof(FFT_CalibrationPrintText) - offset - 1U;
    offset = (uint16_t)(offset + length);

    (void)HAL_UART_Transmit(&huart1,
                            (uint8_t *)FFT_CalibrationPrintText,
                            offset,
                            100U);
#else
    (void)samples;
    (void)block_sequence;
#endif
}

/* 抗干扰模式校准发送接口
   ACAL字段与CAL主体顺序一致,每组谐波额外发送缩放前原始幅值和当前校准幅值,
   用于同时拟合抗干扰模式的峰峰值、真有效值、各次谐波幅值和相位补偿 */
void FFT_AntiInterferenceCalibration_Print(const float32_t *samples,
                                           uint32_t block_sequence)
{
#if USART1_TX_DEBUG_ENABLE
    float32_t minimum = 3300.0f;
    float32_t maximum = 0.0f;
    float32_t sum = 0.0f;
    float32_t voltage_scale;
    float32_t inverse_voltage_scale;
    uint32_t saturated_count = 0U;
    uint16_t sample_index;
    uint16_t peak;
    uint16_t offset;
    int length;

    if(samples == NULL ||
       CurrentMeasurementMode != MEASUREMENT_MODE_ANTI_INTERFERENCE)
    {
        return;
    }

    FFT_CalibrationPrintDivider++;
    if(FFT_CalibrationPrintDivider < FFT_CALIBRATION_PRINT_DECIMATION)
    {
        return;
    }
    FFT_CalibrationPrintDivider = 0U;

    for(sample_index = 0U; sample_index < FFT_LEN; sample_index++)
    {
        float32_t sample = samples[sample_index];

        if(sample < minimum) minimum = sample;
        if(sample > maximum) maximum = sample;
        if(sample <= 2.0f || sample >= 3298.0f) saturated_count++;
        sum += sample;
    }

    voltage_scale = FFT_GetVoltageMeasurementScale();
    inverse_voltage_scale =
        (voltage_scale != 0.0f) ? (1.0f / voltage_scale) : 0.0f;
    length = snprintf(
        FFT_CalibrationPrintText,
        sizeof(FFT_CalibrationPrintText),
        "ACAL,1,%lu,%lu,%u,%.6f,%.6f,%u,%u,"
        "%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f",
        (unsigned long)block_sequence,
        (unsigned long)FFT_CalibrationFrameResult.sample_rate_hz,
        (unsigned int)CurrentMeasurementMode,
        (double)FFT_50OhmCalibrationFactor,
        (double)voltage_scale,
        (unsigned int)FFT_CalibrationFrameResult.valid,
        (unsigned int)FFT_CalibrationFrameResult.peak_count,
        (double)FFT_CalibrationFrameResult.fundamental_freq_hz,
        (double)(FFT_CalibrationFrameResult.peak_to_peak_mv *
                 inverse_voltage_scale),
        (double)(FFT_CalibrationFrameResult.true_rms_mv *
                 inverse_voltage_scale),
        (double)FFT_CalibrationFrameResult.peak_to_peak_mv,
        (double)FFT_CalibrationFrameResult.true_rms_mv,
        (double)FFT_SpecAnalyzer_Result.peak_to_peak_mv,
        (double)FFT_SpecAnalyzer_Result.true_rms_mv,
        (double)FFT_CalibrationFrameResult.dc_mv);
    if(length <= 0) return;
    if(length >= (int)sizeof(FFT_CalibrationPrintText))
        length = sizeof(FFT_CalibrationPrintText) - 1U;
    offset = (uint16_t)length;

    for(peak = 0U; peak < FFT_SIGNAL_COMPONENT_COUNT; peak++)
    {
        uint16_t harmonic_order = 0U;
        float32_t frequency_hz = 0.0f;
        float32_t magnitude_mv = 0.0f;
        float32_t phase_rad = 0.0f;

        if(peak < FFT_CalibrationFrameResult.peak_count)
        {
            harmonic_order =
                FFT_CalibrationFrameResult.every_peak_harmonic_order[peak];
            frequency_hz =
                FFT_CalibrationFrameResult.every_peak_freq_point[peak] *
                FFT_CalibrationFrameResult.resolution_hz;
            magnitude_mv =
                FFT_CalibrationFrameResult.every_peak_mag_mv[peak];
            phase_rad =
                FFT_CalibrationFrameResult.every_peak_phase_rad[peak];
        }

        length = snprintf(
            &FFT_CalibrationPrintText[offset],
            sizeof(FFT_CalibrationPrintText) - offset,
            ",%u,%.3f,%.3f,%.3f,%.6f",
            (unsigned int)harmonic_order,
            (double)frequency_hz,
            (double)(magnitude_mv * inverse_voltage_scale),
            (double)magnitude_mv,
            (double)phase_rad);
        if(length <= 0) return;
        if(length >= (int)(sizeof(FFT_CalibrationPrintText) - offset))
        {
            offset = sizeof(FFT_CalibrationPrintText) - 1U;
            break;
        }
        offset = (uint16_t)(offset + length);
    }

    if(offset >= sizeof(FFT_CalibrationPrintText) - 1U) return;
    length = snprintf(
        &FFT_CalibrationPrintText[offset],
        sizeof(FFT_CalibrationPrintText) - offset,
        ",%.3f,%.3f,%.3f,%lu,%lu,%lu,%.3f\r\n",
        (double)minimum,
        (double)maximum,
        (double)(sum / (float32_t)FFT_LEN),
        (unsigned long)saturated_count,
        (unsigned long)ADCs_DMA_OverrunCount,
        (unsigned long)ADCs_ErrorCode,
        (double)(FFT_FittedFundamentalBin *
                 FFT_CalibrationFrameResult.resolution_hz));
    if(length <= 0) return;
    if(length >= (int)(sizeof(FFT_CalibrationPrintText) - offset))
        length = sizeof(FFT_CalibrationPrintText) - offset - 1U;
    offset = (uint16_t)(offset + length);

    (void)HAL_UART_Transmit(&huart1,
                            (uint8_t *)FFT_CalibrationPrintText,
                            offset,
                            100U);
#else
    (void)samples;
    (void)block_sequence;
#endif
}

#define FFT_PHASE_WINDOW_MIN_BLOCKS          (256U)
#define FFT_PHASE_WINDOW_MAX_BLOCKS          (512U)
#define FFT_PHASE_WINDOW_MIN_MS              (1000U)
#define FFT_PHASE_WINDOW_MAX_MS              (2000U)
#define FFT_PHASE_WINDOW_VERIFY_FUNDAMENTAL_TOL_HZ (4.0f)
#define FFT_PHASE_WINDOW_RESET               (1UL << 0)
#define FFT_PHASE_WINDOW_ADC_ERROR           (1UL << 1)
#define FFT_PHASE_WINDOW_CLIPPED             (1UL << 2)
#define FFT_PHASE_WINDOW_MODEL_CHANGED       (1UL << 3)
#define FFT_PHASE_WINDOW_FIT_FAILED          (1UL << 4)
#define FFT_PHASE_WINDOW_TIMEOUT             (1UL << 5)
#define FFT_PHASE_WINDOW_LOW_COHERENCE       (1UL << 6)
#define FFT_PHASE_WINDOW_BAD_SEQUENCE        (1UL << 7)
#define FFT_PHASE_WINDOW_INSUFFICIENT         (1UL << 8)

typedef struct
{
    uint32_t id, flags, start_sequence, end_sequence, verify_sequence;
    uint32_t blocks, elapsed_ms, skipped_blocks, overrun_delta, adc_error;
    uint32_t max_processing_cycles, sample_rate_hz;
    float32_t raw_fundamental_hz, voltage_scale, max_residual_rms_mv;
    float32_t raw_phase_deg[FFT_SIGNAL_COMPONENT_COUNT];
    float32_t phase_deg[FFT_SIGNAL_COMPONENT_COUNT];
    float32_t coherence[FFT_SIGNAL_COMPONENT_COUNT];
    float32_t min_peak_mv[FFT_SIGNAL_COMPONENT_COUNT];
    float32_t max_peak_mv[FFT_SIGNAL_COMPONENT_COUNT];
    uint16_t order[FFT_SIGNAL_COMPONENT_COUNT], count;
    bool valid;
} fft_phase_window_result_t;

/* 独立、非重叠的相位测量窗口。固定频率/阶次时只重复投影，
   Gram逆矩阵每窗建立一次；矩阵临时量复用原CCM工作区。 */
static fft_phase_window_result_t FFT_PhaseWindow_Result;
static struct
{
    float32_t inverse[FFT_FIT_PARAMETER_COUNT][FFT_FIT_PARAMETER_COUNT];
    float32_t cos_step[FFT_SIGNAL_COMPONENT_COUNT];
    float32_t sin_step[FFT_SIGNAL_COMPONENT_COUNT];
    float32_t sum_cos[FFT_SIGNAL_COMPONENT_COUNT];
    float32_t sum_sin[FFT_SIGNAL_COMPONENT_COUNT];
    float32_t reference_peak[FFT_SIGNAL_COMPONENT_COUNT];
    uint32_t start_ms, last_sequence, overrun_start, next_id;
    bool active, verifying, pending;
} FFT_PhaseWindowState;

static bool FFT_PhaseWindow_IsVerifying(void)
{
    return FFT_PhaseWindowState.active && FFT_PhaseWindowState.verifying;
}

static float32_t FFT_PhaseWindow_Wrap(float32_t radians)
{
    float32_t degrees = fmodf(radians * (180.0f / FFT_PI), 360.0f);
    if(degrees < 0.0f) degrees += 360.0f;
    if(degrees >= 360.0f) degrees = 0.0f;
    return degrees;
}

/* 与原联合拟合使用完全相同的振荡器和每128点归一化规则。 */
static void FFT_PhaseWindow_Step(float32_t *cosine, float32_t *sine,
                                  uint16_t sample)
{
    uint16_t p;
    for(p = 0U; p < FFT_PhaseWindow_Result.count; p++)
    {
        float32_t next_cos = cosine[p] * FFT_PhaseWindowState.cos_step[p] -
                            sine[p] * FFT_PhaseWindowState.sin_step[p];
        sine[p] = sine[p] * FFT_PhaseWindowState.cos_step[p] +
                  cosine[p] * FFT_PhaseWindowState.sin_step[p];
        cosine[p] = next_cos;
        if(((sample & 0x7FU) == 0x7FU) && (sample + 1U < FFT_LEN))
        {
            float32_t amplitude;
            arm_sqrt_f32(cosine[p] * cosine[p] + sine[p] * sine[p], &amplitude);
            if(amplitude > 0.0f)
            {
                cosine[p] /= amplitude;
                sine[p] /= amplitude;
            }
        }
    }
}

static bool FFT_PhaseWindow_BuildInverse(void)
{
    float32_t cosine[FFT_SIGNAL_COMPONENT_COUNT], sine[FFT_SIGNAL_COMPONENT_COUNT];
    uint16_t n = FFT_PhaseWindow_Result.count * 2U + 1U;
    uint16_t i, row, column, p;
    memset(FFT_Fit_Matrix, 0, sizeof(FFT_Fit_Matrix));
    memset(FFT_PhaseWindowState.inverse, 0, sizeof(FFT_PhaseWindowState.inverse));
    for(p = 0U; p < FFT_PhaseWindow_Result.count; p++)
    {
        float32_t bin = FFT_PhaseWindow_Result.raw_fundamental_hz *
                        FFT_LEN / FFT_PhaseWindow_Result.sample_rate_hz *
                        FFT_PhaseWindow_Result.order[p];
        float32_t angle = 2.0f * FFT_PI * bin / FFT_LEN;
        FFT_PhaseWindowState.cos_step[p] = arm_cos_f32(angle);
        FFT_PhaseWindowState.sin_step[p] = arm_sin_f32(angle);
        cosine[p] = 1.0f;
        sine[p] = 0.0f;
    }
    for(i = 0U; i < FFT_LEN; i++)
    {
        FFT_Fit_Basis[0] = 1.0f;
        for(p = 0U; p < FFT_PhaseWindow_Result.count; p++)
        {
            FFT_Fit_Basis[2U*p+1U] = cosine[p];
            FFT_Fit_Basis[2U*p+2U] = sine[p];
        }
        for(row = 0U; row < n; row++)
            for(column = row; column < n; column++)
                FFT_Fit_Matrix[row][column] += FFT_Fit_Basis[row] * FFT_Fit_Basis[column];
        FFT_PhaseWindow_Step(cosine, sine, i);
    }
    for(row = 0U; row < n; row++)
    {
        for(column = row; column < n; column++)
        {
            FFT_Fit_Matrix[row][column] /= FFT_LEN;
            FFT_Fit_Matrix[column][row] = FFT_Fit_Matrix[row][column];
        }
        FFT_PhaseWindowState.inverse[row][row] = 1.0f;
    }
    for(column = 0U; column < n; column++)
    {
        uint16_t pivot = column;
        float32_t divisor;
        for(row = column + 1U; row < n; row++)
            if(fabsf(FFT_Fit_Matrix[row][column]) > fabsf(FFT_Fit_Matrix[pivot][column])) pivot = row;
        if(!(fabsf(FFT_Fit_Matrix[pivot][column]) > 0.000001f)) return false;
        if(pivot != column)
        {
            for(i = 0U; i < n; i++)
            {
                float32_t swap = FFT_Fit_Matrix[column][i];
                FFT_Fit_Matrix[column][i] = FFT_Fit_Matrix[pivot][i];
                FFT_Fit_Matrix[pivot][i] = swap;
                swap = FFT_PhaseWindowState.inverse[column][i];
                FFT_PhaseWindowState.inverse[column][i] = FFT_PhaseWindowState.inverse[pivot][i];
                FFT_PhaseWindowState.inverse[pivot][i] = swap;
            }
        }
        divisor = FFT_Fit_Matrix[column][column];
        for(i = 0U; i < n; i++)
        {
            FFT_Fit_Matrix[column][i] /= divisor;
            FFT_PhaseWindowState.inverse[column][i] /= divisor;
        }
        for(row = 0U; row < n; row++)
        {
            float32_t factor;
            if(row == column) continue;
            factor = FFT_Fit_Matrix[row][column];
            for(i = 0U; i < n; i++)
            {
                FFT_Fit_Matrix[row][i] -= factor * FFT_Fit_Matrix[column][i];
                FFT_PhaseWindowState.inverse[row][i] -= factor * FFT_PhaseWindowState.inverse[column][i];
            }
        }
    }
    return true;
}

static bool FFT_PhaseWindow_Project(const float32_t *samples,
                                     float32_t *amplitude, float32_t *phase,
                                     float32_t *residual)
{
    float32_t mean = 0.0f, energy = 0.0f;
    uint16_t peak_count = FFT_PhaseWindow_Result.count;
    uint16_t n = peak_count * 2U + 1U;
    uint16_t i, p, row, column;
    for(i = 0U; i < FFT_LEN; i++)
    {
        if(!(samples[i] > 2.0f && samples[i] < 3298.0f)) return false;
        mean += samples[i];
    }
    mean /= FFT_LEN;
    memset(FFT_Fit_Vector, 0, sizeof(FFT_Fit_Vector));
    for(i = 0U; i < FFT_LEN; i++)
    {
        float32_t sample = samples[i] - mean;
        FFT_Fit_Vector[0] += sample;
        energy += sample * sample;
    }
    /* 每个分量连续处理整块，振荡器与投影和留在局部标量中。
       每个投影仍按样本顺序累加，旋转公式和每128点归一化保持原样。 */
    for(p = 0U; p < peak_count; p++)
    {
        float32_t cosine = 1.0f, sine = 0.0f;
        float32_t sum_cos = 0.0f, sum_sin = 0.0f;
        float32_t cos_step = FFT_PhaseWindowState.cos_step[p];
        float32_t sin_step = FFT_PhaseWindowState.sin_step[p];
        for(i = 0U; i < FFT_LEN; i++)
        {
            float32_t sample = samples[i] - mean;
            float32_t next_cos;
            sum_cos += sample * cosine;
            sum_sin += sample * sine;
            next_cos = cosine * cos_step - sine * sin_step;
            sine = sine * cos_step + cosine * sin_step;
            cosine = next_cos;
            if(((i & 0x7FU) == 0x7FU) && (i + 1U < FFT_LEN))
            {
                float32_t oscillator_amplitude;
                arm_sqrt_f32(cosine*cosine+sine*sine, &oscillator_amplitude);
                if(oscillator_amplitude > 0.0f)
                {
                    cosine /= oscillator_amplitude;
                    sine /= oscillator_amplitude;
                }
            }
        }
        FFT_Fit_Vector[2U*p+1U] = sum_cos;
        FFT_Fit_Vector[2U*p+2U] = sum_sin;
    }
    for(row = 0U; row < n; row++) FFT_Fit_Vector[row] /= FFT_LEN;
    for(row = 0U; row < n; row++)
    {
        FFT_Fit_Solution[row] = 0.0f;
        for(column = 0U; column < n; column++)
            FFT_Fit_Solution[row] += FFT_PhaseWindowState.inverse[row][column] * FFT_Fit_Vector[column];
    }
    energy /= FFT_LEN;
    mean = (energy * 0.0001f > 0.05f) ? energy * 0.0001f : 0.05f;
    for(row = 0U; row < n; row++) energy -= FFT_Fit_Solution[row] * FFT_Fit_Vector[row];
    if(!(energy >= -mean)) return false;
    arm_sqrt_f32((energy > 0.0f) ? energy : 0.0f, residual);
    for(p = 0U; p < peak_count; p++)
    {
        float32_t c = FFT_Fit_Solution[2U*p+1U], s = FFT_Fit_Solution[2U*p+2U];
        arm_sqrt_f32(c*c+s*s, &amplitude[p]);
        phase[p] = atan2f(c, s);
    }
    return true;
}

static void FFT_PhaseWindow_Finish(uint32_t flags, uint32_t now_ms)
{
    const float32_t frequency_hz = FFT_SnapFrequencyToGrid(
        FFT_PhaseWindow_Result.raw_fundamental_hz * FFT_FREQUENCY_CALIBRATION_FACTOR);
    const float32_t fundamental_correction = FFT_GetConventionalPhaseCalibrationRad(frequency_hz);
    const float32_t raw_fundamental_peak_mv = 0.5f *
        (FFT_PhaseWindow_Result.min_peak_mv[0] + FFT_PhaseWindow_Result.max_peak_mv[0]);
    const float32_t weak_reference_correction =
        FFT_GetWeakFundamentalPhaseCorrectionRad(raw_fundamental_peak_mv);
    uint16_t p;
    FFT_PhaseWindow_Result.flags |= flags;
    FFT_PhaseWindow_Result.elapsed_ms = now_ms - FFT_PhaseWindowState.start_ms;
    FFT_PhaseWindow_Result.overrun_delta = ADCs_DMA_OverrunCount - FFT_PhaseWindowState.overrun_start;
    FFT_PhaseWindow_Result.adc_error |= ADCs_ErrorCode;
    if(FFT_PhaseWindow_Result.adc_error != 0U) FFT_PhaseWindow_Result.flags |= FFT_PHASE_WINDOW_ADC_ERROR;
    if(FFT_PhaseWindow_Result.elapsed_ms > FFT_PHASE_WINDOW_MAX_MS)
        FFT_PhaseWindow_Result.flags |= FFT_PHASE_WINDOW_TIMEOUT;
    if(FFT_PhaseWindow_Result.blocks < FFT_PHASE_WINDOW_MIN_BLOCKS ||
       FFT_PhaseWindow_Result.elapsed_ms < FFT_PHASE_WINDOW_MIN_MS)
        FFT_PhaseWindow_Result.flags |= FFT_PHASE_WINDOW_INSUFFICIENT;
    for(p = 0U; p < FFT_PhaseWindow_Result.count; p++)
    {
        float32_t c = FFT_PhaseWindowState.sum_cos[p], s = FFT_PhaseWindowState.sum_sin[p];
        float32_t coherence, raw = atan2f(s, c);
        arm_sqrt_f32(c*c+s*s, &coherence);
        if(FFT_PhaseWindow_Result.blocks > 0U) coherence /= FFT_PhaseWindow_Result.blocks;
        FFT_PhaseWindow_Result.coherence[p] = coherence;
        if(!(coherence >= 0.98f)) FFT_PhaseWindow_Result.flags |= FFT_PHASE_WINDOW_LOW_COHERENCE;
        FFT_PhaseWindow_Result.raw_phase_deg[p] = FFT_PhaseWindow_Wrap(raw);
        /* 在与单帧结果相同的频率口径下补偿窗口相位。 */
        raw -= FFT_GetConventionalPhaseCalibrationRad(frequency_hz * FFT_PhaseWindow_Result.order[p]);
        raw += FFT_PhaseWindow_Result.order[p] * fundamental_correction;
        if(FFT_PhaseWindow_Result.order[p] > 1U)
            raw -= FFT_PhaseWindow_Result.order[p] * weak_reference_correction;
        FFT_PhaseWindow_Result.phase_deg[p] = FFT_PhaseWindow_Wrap(raw);
    }
    FFT_PhaseWindow_Result.valid = FFT_PhaseWindow_Result.flags == 0U;
    FFT_PhaseWindowState.active = false;
    FFT_PhaseWindowState.verifying = false;
    FFT_PhaseWindowState.pending = true;
}

static void FFT_PhaseWindow_Init(void)
{
    memset(&FFT_PhaseWindowState, 0, sizeof(FFT_PhaseWindowState));
    memset(&FFT_PhaseWindow_Result, 0, sizeof(FFT_PhaseWindow_Result));
}

static void FFT_PhaseWindow_Reset(void)
{
    if(FFT_PhaseWindowState.active)
        FFT_PhaseWindow_Result.flags |= FFT_PHASE_WINDOW_RESET;
    FFT_PhaseWindow_Result.valid = false;
}

bool FFT_PhaseWindow_Process(const float32_t *samples, uint32_t sample_rate_hz,
                            uint32_t sequence, uint32_t now_ms)
{
    float32_t amplitude[FFT_SIGNAL_COMPONENT_COUNT], phase[FFT_SIGNAL_COMPONENT_COUNT], residual;
    uint32_t delta;
    uint16_t p;
    if(!FFT_PhaseWindowState.active)
    {
        FFT_PhaseWindowState.start_ms = now_ms;
        return false;
    }
    if(CurrentMeasurementMode != MEASUREMENT_MODE_CONVENTIONAL ||
       FFT_PhaseWindow_Result.voltage_scale != FFT_GetVoltageMeasurementScale() ||
       sample_rate_hz != FFT_PhaseWindow_Result.sample_rate_hz)
        FFT_PhaseWindow_Result.flags |= FFT_PHASE_WINDOW_MODEL_CHANGED;
    if(ADCs_ErrorCode != 0U) FFT_PhaseWindow_Result.flags |= FFT_PHASE_WINDOW_ADC_ERROR;
    if(now_ms - FFT_PhaseWindowState.start_ms >= FFT_PHASE_WINDOW_MAX_MS)
        FFT_PhaseWindow_Result.flags |= FFT_PHASE_WINDOW_TIMEOUT;
    if(FFT_PhaseWindow_Result.flags != 0U)
    {
        FFT_PhaseWindow_Finish(0U, now_ms);
        return CurrentMeasurementMode == MEASUREMENT_MODE_CONVENTIONAL;
    }
    if((FFT_PhaseWindow_Result.blocks >= FFT_PHASE_WINDOW_MIN_BLOCKS &&
        now_ms - FFT_PhaseWindowState.start_ms >= FFT_PHASE_WINDOW_MIN_MS) ||
       FFT_PhaseWindow_Result.blocks >= FFT_PHASE_WINDOW_MAX_BLOCKS)
    {
        FFT_PhaseWindowState.verifying = true;
        return false;
    }
    delta = sequence - FFT_PhaseWindowState.last_sequence;
    if(delta == 0U || delta >= 0x80000000UL)
    {
        FFT_PhaseWindow_Finish(FFT_PHASE_WINDOW_BAD_SEQUENCE, now_ms);
        return true;
    }
    FFT_PhaseWindow_Result.skipped_blocks += delta - 1U;
    FFT_PhaseWindowState.last_sequence = sequence;
    if(samples == NULL || !FFT_PhaseWindow_Project(samples, amplitude, phase, &residual))
    {
        FFT_PhaseWindow_Finish(FFT_PHASE_WINDOW_CLIPPED | FFT_PHASE_WINDOW_FIT_FAILED, now_ms);
        return true;
    }
    if(residual > FFT_PhaseWindow_Result.max_residual_rms_mv) FFT_PhaseWindow_Result.max_residual_rms_mv = residual;
    for(p = 0U; p < FFT_PhaseWindow_Result.count; p++)
    {
        if(!(amplitude[p] >= FFT_SIGNAL_MAG_MIN_MV &&
             amplitude[p] >= FFT_PhaseWindowState.reference_peak[p] * 0.75f &&
             amplitude[p] <= FFT_PhaseWindowState.reference_peak[p] * 1.25f))
        {
            FFT_PhaseWindow_Finish(FFT_PHASE_WINDOW_MODEL_CHANGED, now_ms);
            return true;
        }
    }
    /* 当前分量仍匹配时，残差偏大的采样块跳过，由后续块补足窗口。 */
    if(!(residual <= 6.0f))
    {
        FFT_PhaseWindow_Result.skipped_blocks++;
        return true;
    }
    if(FFT_PhaseWindow_Result.blocks == 0U) FFT_PhaseWindow_Result.start_sequence = sequence;
    FFT_PhaseWindow_Result.end_sequence = sequence;
    for(p = 0U; p < FFT_PhaseWindow_Result.count; p++)
    {
        float32_t relative = phase[p] - FFT_PhaseWindow_Result.order[p] * phase[0];
        /* libm圆函数避免对较大相对角使用CMSIS查表时的周期边界误差。 */
        FFT_PhaseWindowState.sum_cos[p] += cosf(relative);
        FFT_PhaseWindowState.sum_sin[p] += sinf(relative);
        if(FFT_PhaseWindow_Result.blocks == 0U || amplitude[p] < FFT_PhaseWindow_Result.min_peak_mv[p])
            FFT_PhaseWindow_Result.min_peak_mv[p] = amplitude[p];
        if(amplitude[p] > FFT_PhaseWindow_Result.max_peak_mv[p]) FFT_PhaseWindow_Result.max_peak_mv[p] = amplitude[p];
    }
    FFT_PhaseWindow_Result.blocks++;
    return true;
}

static bool FFT_PhaseWindow_FullFrameMatches(void)
{
    uint16_t p, j;
    if(FFT_PhaseWindowSeed.count != FFT_PhaseWindow_Result.count ||
       !(fabsf(FFT_PhaseWindowSeed.fundamental_hz -
               FFT_PhaseWindow_Result.raw_fundamental_hz) <= FFT_PHASE_WINDOW_VERIFY_FUNDAMENTAL_TOL_HZ)) return false;
    for(p = 0U; p < FFT_PhaseWindow_Result.count; p++)
    {
        for(j = 0U; j < FFT_PhaseWindowSeed.count; j++)
            if(FFT_PhaseWindowSeed.order[j] == FFT_PhaseWindow_Result.order[p]) break;
        if(j >= FFT_PhaseWindowSeed.count ||
           !(FFT_PhaseWindowSeed.magnitude_mv[j] >= FFT_PhaseWindowState.reference_peak[p] * 0.75f &&
             FFT_PhaseWindowSeed.magnitude_mv[j] <= FFT_PhaseWindowState.reference_peak[p] * 1.25f)) return false;
    }
    return true;
}

static void FFT_PhaseWindow_ApplyForDisplay(void)
{
    uint16_t p, j;
    for(p = 0U; p < FFT_SpecAnalyzer_Result.peak_count; p++)
        for(j = 0U; j < FFT_PhaseWindow_Result.count; j++)
            if(FFT_SpecAnalyzer_Result.every_peak_harmonic_order[p] == FFT_PhaseWindow_Result.order[j])
                FFT_SpecAnalyzer_Result.every_peak_phase_deg[p] = FFT_PhaseWindow_Result.phase_deg[j];
}

void FFT_PhaseWindow_ObserveFullFrame(bool valid, const float32_t *samples,
                                     uint32_t sample_rate_hz,
                                     uint32_t sequence, uint32_t now_ms)
{
    uint16_t p, j, count;
    if(FFT_PhaseWindowState.pending) return;
    if(FFT_PhaseWindowState.active && FFT_PhaseWindowState.verifying)
    {
        uint32_t delta = sequence - FFT_PhaseWindowState.last_sequence;
        bool frame_matches = valid && FFT_CalibrationFrameResult.valid &&
                             FFT_PhaseWindow_FullFrameMatches();
        FFT_PhaseWindow_Result.verify_sequence = sequence;
        if(delta == 0U || delta >= 0x80000000UL)
            FFT_PhaseWindow_Result.flags |= FFT_PHASE_WINDOW_BAD_SEQUENCE;
        if(!frame_matches)
            FFT_PhaseWindow_Result.flags |= FFT_PHASE_WINDOW_MODEL_CHANGED;
        if(samples == NULL) FFT_PhaseWindow_Result.flags |= FFT_PHASE_WINDOW_FIT_FAILED;
        else for(j = 0U; j < FFT_LEN; j++)
            if(!(samples[j] > 2.0f && samples[j] < 3298.0f)) FFT_PhaseWindow_Result.flags |= FFT_PHASE_WINDOW_CLIPPED;
        FFT_PhaseWindow_Finish(0U, now_ms);
        /* PCAL 继续记录诊断标志，分量页显示匹配窗口的实测相位。 */
        if(frame_matches && FFT_PhaseWindow_Result.blocks > 0U)
            FFT_PhaseWindow_ApplyForDisplay();
        return;
    }
    if(CurrentMeasurementMode != MEASUREMENT_MODE_CONVENTIONAL ||
       !valid || !FFT_CalibrationFrameResult.valid || sample_rate_hz == 0U)
        return;

    count = FFT_PhaseWindowSeed.count;
    if(count == 0U || count > FFT_SIGNAL_COMPONENT_COUNT) return;
    memset(&FFT_PhaseWindow_Result, 0, sizeof(FFT_PhaseWindow_Result));
    memset(FFT_PhaseWindowState.sum_cos, 0, sizeof(FFT_PhaseWindowState.sum_cos));
    memset(FFT_PhaseWindowState.sum_sin, 0, sizeof(FFT_PhaseWindowState.sum_sin));
    FFT_PhaseWindow_Result.id = ++FFT_PhaseWindowState.next_id;
    FFT_PhaseWindow_Result.raw_fundamental_hz = FFT_PhaseWindowSeed.fundamental_hz;
    FFT_PhaseWindow_Result.sample_rate_hz = sample_rate_hz;
    FFT_PhaseWindow_Result.voltage_scale = FFT_GetVoltageMeasurementScale();
    FFT_PhaseWindow_Result.count = count;
    /* 排序确保第0项是实测H1，不能以最大幅度分量充当基波。 */
    for(p = 0U; p < count; p++)
    {
        uint16_t best = FFT_HARMONIC_ORDER_MAX + 1U;
        for(j = 0U; j < count; j++)
            if(FFT_PhaseWindowSeed.order[j] < best &&
               (p == 0U || FFT_PhaseWindowSeed.order[j] > FFT_PhaseWindow_Result.order[p-1U]))
                best = FFT_PhaseWindowSeed.order[j];
        if(best > FFT_HARMONIC_ORDER_MAX) return;
        FFT_PhaseWindow_Result.order[p] = best;
        for(j = 0U; j < count; j++) if(FFT_PhaseWindowSeed.order[j] == best) break;
        FFT_PhaseWindowState.reference_peak[p] = FFT_PhaseWindowSeed.magnitude_mv[j];
    }
    FFT_PhaseWindowState.active = true;
    FFT_PhaseWindowState.verifying = false;
    FFT_PhaseWindowState.last_sequence = sequence;
    FFT_PhaseWindowState.overrun_start = ADCs_DMA_OverrunCount;
    if(FFT_PhaseWindow_Result.order[0] != 1U || !FFT_PhaseWindow_BuildInverse())
        FFT_PhaseWindow_Finish(FFT_PHASE_WINDOW_FIT_FAILED, now_ms);
}

void FFT_PhaseWindow_RecordCycles(uint32_t cycles)
{
    if(cycles > FFT_PhaseWindow_Result.max_processing_cycles)
        FFT_PhaseWindow_Result.max_processing_cycles = cycles;
}

void FFT_PhaseWindow_Print(uint32_t now_ms)
{
    /* 主循环无ADC就绪帧时也调用，采集停滞不能静默保留有效状态。 */
    if(FFT_PhaseWindowState.active &&
       now_ms - FFT_PhaseWindowState.start_ms >= FFT_PHASE_WINDOW_MAX_MS)
        FFT_PhaseWindow_Finish(FFT_PHASE_WINDOW_TIMEOUT, now_ms);
    if(!FFT_PhaseWindowState.pending) return;
    FFT_PhaseWindowState.pending = false;
    FFT_PhaseWindow_Result.elapsed_ms = now_ms - FFT_PhaseWindowState.start_ms;
    FFT_PhaseWindow_Result.overrun_delta = ADCs_DMA_OverrunCount - FFT_PhaseWindowState.overrun_start;
    FFT_PhaseWindow_Result.adc_error |= ADCs_ErrorCode;
    if(FFT_PhaseWindow_Result.adc_error != 0U)
    {
        FFT_PhaseWindow_Result.flags |= FFT_PHASE_WINDOW_ADC_ERROR;
        FFT_PhaseWindow_Result.valid = false;
    }
    /* 计入最终完整 FFT 的耗时，并为串口发送预留 100 ms。 */
    if(FFT_PhaseWindow_Result.elapsed_ms > FFT_PHASE_WINDOW_MAX_MS - 100U)
    {
        FFT_PhaseWindow_Result.flags |= FFT_PHASE_WINDOW_TIMEOUT;
        FFT_PhaseWindow_Result.valid = false;
    }
#if USART1_TX_DEBUG_ENABLE
    uint16_t p;
    int length, offset;
    offset = snprintf(FFT_CalibrationPrintText, sizeof(FFT_CalibrationPrintText),
        "PCAL,1,%lu,%u,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%.6f,%.6f,%.6f,%u",
        (unsigned long)FFT_PhaseWindow_Result.id, (unsigned int)FFT_PhaseWindow_Result.valid,
        (unsigned long)FFT_PhaseWindow_Result.flags, (unsigned long)FFT_PhaseWindow_Result.sample_rate_hz,
        (unsigned long)FFT_PhaseWindow_Result.start_sequence, (unsigned long)FFT_PhaseWindow_Result.end_sequence,
        (unsigned long)FFT_PhaseWindow_Result.verify_sequence, (unsigned long)FFT_PhaseWindow_Result.blocks,
        (unsigned long)(FFT_PhaseWindow_Result.blocks * FFT_LEN),
        (unsigned long)FFT_PhaseWindowState.start_ms, (unsigned long)now_ms,
        (unsigned long)FFT_PhaseWindow_Result.elapsed_ms,
        (unsigned long)FFT_PhaseWindow_Result.skipped_blocks, (unsigned long)FFT_PhaseWindow_Result.overrun_delta,
        (unsigned long)FFT_PhaseWindow_Result.adc_error, (unsigned long)FFT_PhaseWindow_Result.max_processing_cycles,
        (double)FFT_PhaseWindow_Result.raw_fundamental_hz, (double)FFT_PhaseWindow_Result.voltage_scale,
        (double)FFT_PhaseWindow_Result.max_residual_rms_mv, (unsigned int)FFT_PhaseWindow_Result.count);
    if(offset <= 0 || offset >= (int)sizeof(FFT_CalibrationPrintText)) return;
    for(p = 0U; p < FFT_SIGNAL_COMPONENT_COUNT; p++)
    {
        length = snprintf(FFT_CalibrationPrintText + offset, sizeof(FFT_CalibrationPrintText) - offset,
            ",%u,%.6f,%.6f,%.6f,%.6f,%.6f", (unsigned int)FFT_PhaseWindow_Result.order[p],
            (double)FFT_PhaseWindow_Result.raw_phase_deg[p], (double)FFT_PhaseWindow_Result.phase_deg[p],
            (double)FFT_PhaseWindow_Result.coherence[p], (double)FFT_PhaseWindow_Result.min_peak_mv[p],
            (double)FFT_PhaseWindow_Result.max_peak_mv[p]);
        if(length <= 0 || length >= (int)(sizeof(FFT_CalibrationPrintText) - offset)) return;
        offset += length;
    }
    if(offset + 2 >= (int)sizeof(FFT_CalibrationPrintText)) return;
    FFT_CalibrationPrintText[offset++] = '\r'; FFT_CalibrationPrintText[offset++] = '\n';
    (void)HAL_UART_Transmit(&huart1, (uint8_t *)FFT_CalibrationPrintText, (uint16_t)offset, 100U);
#endif
}

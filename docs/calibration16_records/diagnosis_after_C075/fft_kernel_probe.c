
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>
typedef float float32_t;
#define FFT_LEN 4096U
#define FFT_PEAK_COUNT 5U
#define FFT_FIT_PARAMETER_COUNT 11U
#define FFT_PI (3.14159265358979323846f)
#define FFT_GOLDEN_RATIO (0.61803398875f)
#define FFT_FREQUENCY_REFINE_ITERATIONS 6U
#define FFT_FREQUENCY_GRID_HZ (500.0f)
#define FFT_FREQUENCY_GRID_SNAP_TOLERANCE_HZ (250.0f)
static float32_t FFT_Fit_Matrix[11][11],FFT_Fit_Vector[11],FFT_Fit_Solution[11],FFT_Fit_Basis[11];
static float32_t arm_cos_f32(float32_t x){return cosf(x);}
static float32_t arm_sin_f32(float32_t x){return sinf(x);}
static int arm_sqrt_f32(float32_t x,float32_t *out){*out=sqrtf(x);return 0;}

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

static float32_t FFT_SnapFrequencyToGrid(float32_t frequency_hz)
{
    float32_t grid_frequency = floorf(frequency_hz / FFT_FREQUENCY_GRID_HZ + 0.5f) *
                               FFT_FREQUENCY_GRID_HZ;
    float32_t difference = frequency_hz - grid_frequency;

    if(difference < 0.0f) difference = -difference;
    return (difference <= FFT_FREQUENCY_GRID_SNAP_TOLERANCE_HZ) ?
           grid_frequency : frequency_hz;
}

static double wrap(double x){x=fmod(x+180.,360.);if(x<0)x+=360.;return x-180.;}
static uint32_t random_state;
static double noise(double sigma){random_state=1664525U*random_state+1013904223U;return ((double)(random_state>>8)/16777216.-.5)*sqrt(12.)*sigma;}
int main(int argc,char **argv){
    int centered=argc>1?atoi(argv[1]):0;
    int refine=argc>2?atoi(argv[2]):0;
    double sigma=argc>3?atof(argv[3]):0.;
    double quantum=argc>4?atof(argv[4]):0.;
    const int frames=128,orders[5]={1,2,5,9,16};
    const double amplitudes[5]={14.376154375,8.4034534687499995,5.8899582500000003,4.3672032812500001,3.7813878125000002};
    const double phases[5]={0.,45.,135.,225.,315.};
    const double fs=2000000,f1=29997.744140999999,dc=179.99714665625001;
    float samples[FFT_LEN],bins[5],a[5],phase[5],fitted_dc;
    double sum=0.,sumsq=0.,maxerr=0.,minerr=1e9,maxsigned=-1e9,maxfreq=0.,maxamp=0.;
    random_state=0x51a37b29U;
    for(int frame=0;frame<frames;frame++){
        double start=2.*3.14159265358979323846*(frame+.37)/frames;
        double mean=0.;
        for(unsigned i=0;i<FFT_LEN;i++){
            double value=dc;
            for(int h=0;h<5;h++)value+=amplitudes[h]*sin(2.*3.14159265358979323846*(f1*orders[h]/fs)*i+orders[h]*start+phases[h]*3.14159265358979323846/180.);
            value+=noise(sigma);
            if(quantum>0.)value=nearbyint(value/quantum)*quantum;
            samples[i]=(float)value;mean+=samples[i];
        }
        if(centered)for(unsigned i=0;i<FFT_LEN;i++)samples[i]-=(float)(mean/FFT_LEN);
        float fundamental=(float)(f1/fs*FFT_LEN);
        if(refine){float aa;float coarse=(float)(f1*16/fs*FFT_LEN);fundamental=FFT_RefinePeakBin(samples,coarse,&aa)/16.f;}
        double freqerror=(double)fundamental*fs/FFT_LEN-f1;
        if(fabs(freqerror)>maxfreq)maxfreq=fabs(freqerror);
        for(int h=0;h<5;h++)bins[h]=fundamental*orders[h];
        if(!FFT_FitMultipleTones(samples,bins,5,&fitted_dc,a,phase)){fprintf(stderr,"fit failed\n");return 2;}
        double e=wrap(((double)phase[4]-16.*phase[0])*180./3.14159265358979323846-phases[4]);
        sum+=e;sumsq+=e*e;if(fabs(e)>maxerr)maxerr=fabs(e);if(e<minerr)minerr=e;if(e>maxsigned)maxsigned=e;
        for(int h=0;h<5;h++)if(fabs(a[h]-amplitudes[h])>maxamp)maxamp=fabs(a[h]-amplitudes[h]);
    }
    float grid=FFT_SnapFrequencyToGrid(31250.f);
    printf("{\"centered\":%d,\"refined\":%d,\"noise_rms_mv\":%.9g,\"quantization_step_mv\":%.9g,\"frames\":%d,\"h16_mean_error_deg\":%.9g,\"h16_stddev_deg\":%.9g,\"h16_maximum_error_deg\":%.9g,\"h16_error_floor_deg\":%.9g,\"maximum_fundamental_error_hz\":%.9g,\"maximum_amplitude_error_mv\":%.9g,\"grid_endpoint_original_h16_hz\":%.9g,\"grid_endpoint_continuous_candidate_h16_hz\":500000}\n",centered,refine,sigma,quantum,frames,sum/frames,sqrt(fmax(0.,sumsq/frames-(sum/frames)*(sum/frames))),maxerr,(maxsigned-minerr)/2,maxfreq,maxamp,(double)grid*16.);
    return 0;
}

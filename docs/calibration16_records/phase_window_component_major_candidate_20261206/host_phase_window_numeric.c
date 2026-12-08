
#include "main.h"
#define D_PI 3.1415926535897932384626433832795
MeasurementMode_t CurrentMeasurementMode;
UART_HandleTypeDef huart1;
uint32_t ADCs_DMA_OverrunCount,ADCs_ErrorCode;
static char uart_text[2048];
static size_t uart_length;
static unsigned uart_calls;
static int uart_failure;
int HAL_UART_Transmit(UART_HandleTypeDef *p,uint8_t *d,uint16_t n,uint32_t t)
{
    (void)p;(void)t; if(n>=sizeof uart_text)abort();
    uart_calls++;memcpy(uart_text,d,n);uart_text[n]=0;uart_length=n;return uart_failure;
}
arm_status arm_rfft_fast_init_f32(arm_rfft_fast_instance_f32 *s,uint16_t n)
{ s->fftLenRFFT=n;return ARM_MATH_SUCCESS; }
float32_t arm_sin_f32(float32_t x){return sinf(x);}
float32_t arm_cos_f32(float32_t x){return cosf(x);}
arm_status arm_sqrt_f32(float32_t x,float32_t *r){*r=sqrtf(x);return ARM_MATH_SUCCESS;}
void arm_rfft_fast_f32(const arm_rfft_fast_instance_f32 *s,float32_t *in,float32_t *out,uint8_t inv)
{
    static double re[4096],im[4096]; unsigned n=s->fftLenRFFT;
    if(inv){
        re[0]=in[0];im[0]=0;re[n/2]=in[1];im[n/2]=0;
        for(unsigned i=1;i<n/2;i++){re[i]=re[n-i]=in[2*i];im[i]=in[2*i+1];im[n-i]=-im[i];}
    }else for(unsigned i=0;i<n;i++){re[i]=in[i];im[i]=0;}
    for(unsigned i=1,j=0;i<n;i++){
        unsigned b=n>>1;for(;j&b;b>>=1)j^=b;j^=b;
        if(i<j){double t=re[i];re[i]=re[j];re[j]=t;t=im[i];im[i]=im[j];im[j]=t;}
    }
    for(unsigned len=2;len<=n;len<<=1){
        double angle=(inv?2.0:-2.0)*D_PI/len,wr0=cos(angle),wi0=sin(angle);
        for(unsigned i=0;i<n;i+=len){
            double wr=1,wi=0;
            for(unsigned j=0;j<len/2;j++){
                unsigned a=i+j,b=a+len/2;double tr=re[b]*wr-im[b]*wi,ti=re[b]*wi+im[b]*wr;
                re[b]=re[a]-tr;im[b]=im[a]-ti;re[a]+=tr;im[a]+=ti;
                double nr=wr*wr0-wi*wi0;wi=wr*wi0+wi*wr0;wr=nr;
            }
        }
    }
    if(inv){for(unsigned i=0;i<n;i++)out[i]=(float)(re[i]/n);}
    else{out[0]=(float)re[0];out[1]=(float)re[n/2];for(unsigned i=1;i<n/2;i++){out[2*i]=(float)re[i];out[2*i+1]=(float)im[i];}}
}


#include "D:/desktop/STM32/HAL/STM32F407VET6/BoardTesting/docs/calibration16_records/phase_window_component_major_candidate_20261206/FFT_component_major_candidate.c"

static float samples[FFT_LEN];
static double wrap(double x){x=fmod(x+180.,360.);if(x<0.)x+=360.;return x-180.;}
int main(void)
{
    const double freqs[]={10000,20000,31250,100000,125000,250000};
    const unsigned counts[]={5,5,5,5,4,2};
    const unsigned low_orders[]={1,2,5,9,16}, high_orders[]={1,2,3,4,5};
    unsigned cases=0;double max_truth=0,max_old=0,max_amp=0;
    for(unsigned k=0;k<6;k++)for(unsigned variant=0;variant<8;variant++){
        float a[5],p[5],old_a[5],old_p[5],bins[5],dc,res;
        double phase[5],amplitude[5];unsigned count=counts[k];
        FFT_Init();CurrentMeasurementMode=MEASUREMENT_MODE_CONVENTIONAL;
        FFT_PhaseWindow_Result.count=count;FFT_PhaseWindow_Result.sample_rate_hz=2000000;
        FFT_PhaseWindow_Result.raw_fundamental_hz=(float)(freqs[k]/FFT_FREQUENCY_CALIBRATION_FACTOR);
        for(unsigned j=0;j<count;j++){
            unsigned h=k<3?low_orders[j]:high_orders[j];FFT_PhaseWindow_Result.order[j]=h;
            amplitude[j]=(variant&1)?(j==0?2.75:25.):(j==0?70.:15.);
            phase[j]=((variant&2)?359.:1.)*D_PI/180.+.73*h;
            bins[j]=FFT_PhaseWindow_Result.raw_fundamental_hz*FFT_LEN/2000000.*h;
        }
        if(!FFT_PhaseWindow_BuildInverse())return 5;
        for(unsigned i=0;i<FFT_LEN;i++){
            double v=(variant&4)?1650.:175.;
            for(unsigned j=0;j<count;j++)v+=amplitude[j]*sin(2.*D_PI*FFT_PhaseWindow_Result.raw_fundamental_hz*FFT_PhaseWindow_Result.order[j]*i/2000000.+phase[j]);
            samples[i]=(float)v;
        }
        if(!FFT_PhaseWindow_Project(samples,a,p,&res))return 6;
        if(!FFT_FitMultipleTones(samples,bins,count,&dc,old_a,old_p))return 7;
        for(unsigned j=0;j<count;j++){
            unsigned h=FFT_PhaseWindow_Result.order[j];
            double now=(p[j]-h*p[0])*180./D_PI;
            double truth=(phase[j]-h*phase[0])*180./D_PI;
            double old=(old_p[j]-h*old_p[0])*180./D_PI;
            double error=fabs(wrap(now-truth)),difference=fabs(wrap(now-old));
            if(error>max_truth)max_truth=error;if(difference>max_old)max_old=difference;
            if(fabs(a[j]-amplitude[j])>max_amp)max_amp=fabs(a[j]-amplitude[j]);
        }
        cases++;
    }
    printf("{\"cases\":%u,\"max_minus_truth_phase_deg\":%.12g,\"max_minus_old_phase_deg\":%.12g,\"max_amplitude_error_mv\":%.12g}\n",cases,max_truth,max_old,max_amp);
    return max_truth<.03 && max_amp<.002?0:9;
}


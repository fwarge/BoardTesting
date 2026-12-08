
#include "main.h"
#define D_PI 3.1415926535897932384626433832795
MeasurementMode_t CurrentMeasurementMode;
UART_HandleTypeDef huart1;
uint32_t ADCs_DMA_OverrunCount,ADCs_ErrorCode;
static char uart_text[2048];
static size_t uart_length;
static unsigned uart_calls;
int HAL_UART_Transmit(UART_HandleTypeDef *p,uint8_t *d,uint16_t n,uint32_t t)
{
    (void)p;(void)t; if(n>=sizeof uart_text)abort();
    uart_calls++;memcpy(uart_text,d,n);uart_text[n]=0;uart_length=n;return 0;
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



#include GRID_SOURCE
static float samples[FFT_LEN];
static unsigned noise_state=0x5a173b29U;
static double noise_value(double sigma){
    noise_state=1664525U*noise_state+1013904223U;
    return ((double)(noise_state>>8)/16777216.-.5)*sqrt(12.)*sigma;
}
int main(int argc,char **argv){
    if(argc<10)return 2;
    double f0=atof(argv[1]),start=atof(argv[4]),sigma=atof(argv[5]),quantum=atof(argv[6]);
    int mode=atoi(argv[2]),count=atoi(argv[3]),hs[5];double amps[5],phases[5];
    if(count<2||count>5||argc!=7+3*count)return 3;
    for(int k=0;k<count;k++){hs[k]=atoi(argv[7+3*k]);amps[k]=atof(argv[8+3*k]);phases[k]=atof(argv[9+3*k])*D_PI/180.;}
    for(unsigned i=0;i<FFT_LEN;i++){
        double theta=2.*D_PI*(f0/(double)FFT_FREQUENCY_CALIBRATION_FACTOR)*i/2000000.+start,value=175.;
        for(int k=0;k<count;k++)value+=amps[k]*sin(hs[k]*theta+phases[k]);
        value+=noise_value(sigma);if(quantum>0)value=nearbyint(value/quantum)*quantum;
        samples[i]=(float)value;
    }
    FFT_Init();CurrentMeasurementMode=(MeasurementMode_t)mode;FFT_50OhmCalibrationFactor=1.f;
    bool ok=FFT_FreqSpec_Process(samples,2000000);
    printf("{\"process_return\":%s,\"valid\":%s,\"count\":%u,\"mode\":%d,\"raw_fundamental_hz\":%.12g,\"fundamental_output_hz\":%.12g,\"components\":[",
        ok?"true":"false",FFT_CalibrationFrameResult.valid?"true":"false",FFT_CalibrationFrameResult.peak_count,mode,
        (double)FFT_CalibrationRawResult.fundamental_freq_hz,(double)FFT_CalibrationFrameResult.fundamental_freq_hz);
    for(unsigned k=0;k<FFT_CalibrationFrameResult.peak_count;k++){
        if(k)printf(",");
        printf("{\"order\":%u,\"frequency_output_hz\":%.12g,\"amplitude_frame_peak_mv\":%.12g,\"phase_frame_deg\":%.12g}",
            FFT_CalibrationFrameResult.every_peak_harmonic_order[k],
            (double)(FFT_CalibrationFrameResult.every_peak_freq_point[k]*FFT_CalibrationFrameResult.resolution_hz),
            (double)FFT_CalibrationFrameResult.every_peak_mag_mv[k],(double)FFT_CalibrationFrameResult.every_peak_phase_deg[k]);
    }
    printf("]}\n");return 0;
}

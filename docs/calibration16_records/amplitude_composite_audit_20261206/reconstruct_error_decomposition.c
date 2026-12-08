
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


#include "D:/desktop/STM32/HAL/STM32F407VET6/BoardTesting/FFT/FFT.c"


int main(int argc,char **argv){
    if(argc!=3)return 2;FILE *f=fopen(argv[1],"rb");if(!f)return 3;
    uint32_t rows;int variant=atoi(argv[2]);if(fread(&rows,4,1,f)!=1)return 4;
    CurrentMeasurementMode=MEASUREMENT_MODE_CONVENTIONAL;FFT_50OhmCalibrationFactor=1;printf("[");
    for(unsigned row=0;row<rows;row++){
        float data[32],vpp,rms;if(fread(data,sizeof(float),32,f)!=32)return 5;
        FFT_SpecAnalyzer_Result.peak_count=(uint16_t)data[0];FFT_SpecAnalyzer_Result.fundamental_freq_hz=data[1];
        for(unsigned i=0;i<FFT_SpecAnalyzer_Result.peak_count;i++){
            float h=data[2+6*i],a=data[3+6*i],p=data[4+6*i],freq=data[5+6*i],gain;
            if(variant==1 || variant==7){float x=freq/500000.f;gain=1.005155355814f+.093915820780f*x-.111513796561f*x*x+.084983850878f*x*x*x;}
            else gain=FFT_GetConventionalAmplitudeCalibrationFactor(freq,a);
            FFT_SpecAnalyzer_Result.every_peak_harmonic_order[i]=(uint16_t)h;
            FFT_SpecAnalyzer_Result.every_peak_mag_mv[i]=(variant==3 || variant==4)?data[6+6*i]:a*gain;
            FFT_SpecAnalyzer_Result.every_peak_phase_rad[i]=(variant==2 || variant==4 || variant==7)?data[7+6*i]*FFT_PI/180.f:p-FFT_GetConventionalPhaseCalibrationRad(freq);
        }
        if(!FFT_ReconstructSignalMeasurements(&vpp,&rms))return 6;
        if(row)printf(",");printf("{\"vpp_mv\":%.9g,\"rms_mv\":%.9g}",(double)vpp,(double)rms);
    }
    printf("]\n");fclose(f);return 0;
}

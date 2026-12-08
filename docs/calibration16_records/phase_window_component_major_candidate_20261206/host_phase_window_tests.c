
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

#include <assert.h>
static float samples[FFT_LEN];
static uint32_t start_ms, sequence;
static const unsigned orders[5] = {1,2,5,9,16};
static unsigned checks;
static void check(bool ok, const char *name)
{
    if(!ok){fprintf(stderr,"FAIL: %s flags=%lu blocks=%lu elapsed=%lu\n",name,
        (unsigned long)FFT_PhaseWindow_Result.flags,(unsigned long)FFT_PhaseWindow_Result.blocks,
        (unsigned long)FFT_PhaseWindow_Result.elapsed_ms);exit(10);}
    checks++;
}
static void synth(double start, double second_phase, double h2scale)
{
    const double a[5]={10,20,15,15,15}, p[5]={0,45,135,225,315};
    for(unsigned i=0;i<FFT_LEN;i++){
        double v=175., theta=2.*D_PI*(30000./FFT_FREQUENCY_CALIBRATION_FACTOR)*i/2000000.+start;
        for(unsigned j=0;j<5;j++)v+=a[j]*(j==1?h2scale:1.)*sin(orders[j]*theta+(j==1?second_phase:p[j])*D_PI/180.);
        samples[i]=(float)v;
    }
}
static void begin(uint32_t t, uint32_t seq)
{
    FFT_Init();ADCs_ErrorCode=0;ADCs_DMA_OverrunCount=0;uart_failure=0;
    CurrentMeasurementMode=MEASUREMENT_MODE_CONVENTIONAL;FFT_50OhmCalibrationFactor=1;
    start_ms=t;sequence=seq;synth(.17,45,1);
    check(!FFT_PhaseWindow_Process(samples,2000000,sequence,start_ms),"discovery requires full FFT");
    bool ok=FFT_FreqSpec_Process(samples,2000000);
    check(ok && FFT_CalibrationFrameResult.valid,"full discovery valid");
    FFT_PhaseWindow_ObserveFullFrame(ok,samples,2000000,sequence,start_ms+30);
    check(FFT_PhaseWindowState.active && FFT_PhaseWindow_Result.order[0]==1,"sorted H1 reference");
}
static void accumulate(unsigned count, unsigned step, bool alternate)
{
    for(unsigned i=1;i<=count;i++){
        if(alternate)synth(i*.83, i%2?359.:1.,1.);
        check(FFT_PhaseWindow_Process(samples,2000000,++sequence,start_ms+30+i*step),"fast block handled");
        check(FFT_PhaseWindowState.active,"fast block remains active");
    }
}
static void verify(unsigned elapsed)
{
    check(!FFT_PhaseWindow_Process(samples,2000000,++sequence,start_ms+elapsed),"deadline uses full verification");
    FFT_Calibration_Print(samples,sequence);
    check(strncmp(uart_text,"CAL,2,",6)==0,"verification preserves raw CAL");
    unsigned fields=1;for(char *p=uart_text;*p;p++)if(*p==',')fields++;
    check(fields==76,"CAL retains 76 fields");
    FFT_PhaseWindow_ObserveFullFrame(true,samples,2000000,sequence,start_ms+elapsed+30);
}
int main(void)
{
    begin(100,1000);
    accumulate(256,4,true);verify(1060);
    check(FFT_PhaseWindow_Result.valid && FFT_PhaseWindow_Result.blocks==256,"256 block valid window");
    check(fabs(fmod(FFT_PhaseWindow_Result.raw_phase_deg[1]+180.,360.)-180.)<.05,"circular mean across 359/1 degrees");
    fft_result_t raw=FFT_CalibrationFrameResult;
    float initial_phase=FFT_SpecAnalyzer_Result.every_peak_phase_rad[0];
    check(FFT_PhaseWindow_ApplyForDisplay(),"completed phase available for display");
    check(memcmp(&raw,&FFT_CalibrationFrameResult,sizeof(raw))==0 && initial_phase==FFT_SpecAnalyzer_Result.every_peak_phase_rad[0],"CAL and sine phase unchanged");
    uart_failure=1;FFT_PhaseWindow_Print(start_ms+1100);
    check(FFT_PhaseWindowState.pending,"UART failure keeps pending record");
    uart_failure=0;FFT_PhaseWindow_Print(start_ms+1101);
    check(!FFT_PhaseWindowState.pending && strncmp(uart_text,"PCAL,1,",7)==0,"PCAL transmitted");
    unsigned fields=1;for(char *p=uart_text;*p;p++)if(*p==',')fields++;
    check(fields==52,"PCAL has 52 fixed fields");
    FILE *f=fopen("docs/calibration16_records/phase_window_component_major_candidate_20261206/PCAL_example.txt","wb");check(f!=NULL,"example opened");fwrite(uart_text,1,uart_length,f);fclose(f);
    uint32_t last_end=FFT_PhaseWindow_Result.end_sequence;
    synth(.42,45,1);
    check(!FFT_PhaseWindow_Process(samples,2000000,++sequence,start_ms+1200),"new nonoverlapping discovery");
    check(FFT_FreqSpec_Process(samples,2000000),"second full discovery");
    FFT_PhaseWindow_ObserveFullFrame(true,samples,2000000,sequence,start_ms+1230);
    start_ms+=1200;accumulate(256,4,false);verify(1060);
    check(FFT_PhaseWindow_Result.valid && FFT_PhaseWindow_Result.id==2 && FFT_PhaseWindow_Result.start_sequence>last_end,"second window independent");

    begin(UINT32_MAX-500U,UINT32_MAX-100U);accumulate(256,4,false);verify(1060);
    check(FFT_PhaseWindow_Result.valid,"millisecond and sequence wrap");
    begin(0,10);ADCs_ErrorCode=8;FFT_PhaseWindow_Process(samples,2000000,++sequence,40);
    check(!FFT_PhaseWindow_Result.valid && (FFT_PhaseWindow_Result.flags&FFT_PHASE_WINDOW_ADC_ERROR),"ADC error invalid");
    begin(0,10);samples[100]=0;FFT_PhaseWindow_Process(samples,2000000,++sequence,40);
    check(FFT_PhaseWindow_Result.flags&FFT_PHASE_WINDOW_CLIPPED,"clipping invalid");
    begin(0,10);samples[100]=NAN;FFT_PhaseWindow_Process(samples,2000000,++sequence,40);
    check(!FFT_PhaseWindow_Result.valid && FFT_PhaseWindowState.pending,"NaN invalid");
    begin(0,10);synth(.17,45,0);FFT_PhaseWindow_Process(samples,2000000,++sequence,40);
    check(FFT_PhaseWindow_Result.flags&FFT_PHASE_WINDOW_MODEL_CHANGED,"missing H2 invalid");
    begin(0,10);for(unsigned i=0;i<FFT_LEN;i++)samples[i]+=(float)(30.*sin(2.*D_PI*700000.*i/2000000.));
    FFT_PhaseWindow_Process(samples,2000000,++sequence,40);
    check(FFT_PhaseWindow_Result.flags&FFT_PHASE_WINDOW_MODEL_CHANGED,"unexpected tone residual invalid");
    begin(0,10);FFT_PhaseWindow_Process(samples,2000000,sequence,40);
    check(FFT_PhaseWindow_Result.flags&FFT_PHASE_WINDOW_BAD_SEQUENCE,"duplicate block invalid");
    begin(0,10);FFT_PhaseWindow_Process(samples,1000000,++sequence,40);
    check(FFT_PhaseWindow_Result.flags&FFT_PHASE_WINDOW_MODEL_CHANGED,"sample rate change invalid");
    begin(0,10);FFT_50OhmCalibrationFactor=.5;FFT_PhaseWindow_Process(samples,2000000,++sequence,40);
    check(FFT_PhaseWindow_Result.flags&FFT_PHASE_WINDOW_MODEL_CHANGED,"scale change invalid");
    begin(0,10);FFT_ResultAverage_Reset();FFT_PhaseWindow_Process(samples,2000000,++sequence,40);
    check(FFT_PhaseWindow_Result.flags&FFT_PHASE_WINDOW_RESET,"external reset invalidates window");
    begin(0,10);CurrentMeasurementMode=MEASUREMENT_MODE_ANTI_INTERFERENCE;
    check(!FFT_PhaseWindow_Process(samples,2000000,++sequence,40),"anti mode uses original full path");
    check(FFT_PhaseWindow_Result.flags&FFT_PHASE_WINDOW_MODEL_CHANGED,"mode switch invalid");
    begin(0,10);FFT_PhaseWindow_Process(samples,2000000,++sequence,2000);
    check(FFT_PhaseWindow_Result.flags&FFT_PHASE_WINDOW_TIMEOUT,"2 second timeout invalid");
    begin(0,10);FFT_PhaseWindow_Print(2000);
    check(!FFT_PhaseWindowState.active && !FFT_PhaseWindow_Result.valid &&
          (FFT_PhaseWindow_Result.flags&FFT_PHASE_WINDOW_TIMEOUT),"no ADC arrival still emits timeout");
    begin(0,10);accumulate(512,1,false);verify(550);
    check(FFT_PhaseWindow_Result.flags&FFT_PHASE_WINDOW_INSUFFICIENT,"512 blocks cannot bypass 1 second floor");
    begin(0,10);accumulate(256,4,false);
    check(!FFT_PhaseWindow_Process(samples,2000000,++sequence,1060),"changed frequency verification requested");
    FFT_CalibrationRawResult.fundamental_freq_hz+=500;
    FFT_PhaseWindow_ObserveFullFrame(true,samples,2000000,sequence,1090);
    check(FFT_PhaseWindow_Result.flags&FFT_PHASE_WINDOW_MODEL_CHANGED,"final frequency change invalid");
    begin(0,10);accumulate(128,4,false);synth(.17,135,1);
    for(unsigned i=129;i<=256;i++)check(FFT_PhaseWindow_Process(samples,2000000,++sequence,30+4*i),"step block accumulated");
    verify(1060);check(FFT_PhaseWindow_Result.flags&FFT_PHASE_WINDOW_LOW_COHERENCE,"phase step coherence invalid");
    begin(0,10);sequence+=3;ADCs_DMA_OverrunCount=2;accumulate(256,4,false);verify(1060);
    check(FFT_PhaseWindow_Result.valid && FFT_PhaseWindow_Result.skipped_blocks==3 && FFT_PhaseWindow_Result.overrun_delta==2,"gaps explicitly recorded, blocks not called continuous");
    FFT_PhaseWindow_Print(1950);
    check(!FFT_PhaseWindow_Result.valid && (FFT_PhaseWindow_Result.flags&FFT_PHASE_WINDOW_TIMEOUT),"serial response budget enforced");
    begin(0,10);accumulate(256,4,false);verify(1060);
    ADCs_ErrorCode=8;FFT_PhaseWindow_Print(1100);
    check(!FFT_PhaseWindow_Result.valid && (FFT_PhaseWindow_Result.flags&FFT_PHASE_WINDOW_ADC_ERROR),"ADC error before publication invalidates completed window");
    printf("{\"checks\":%u,\"passed\":true,\"state_bytes\":%u,\"result_bytes\":%u}\n",checks,(unsigned)sizeof(FFT_PhaseWindowState),(unsigned)sizeof(FFT_PhaseWindow_Result));
    return 0;
}



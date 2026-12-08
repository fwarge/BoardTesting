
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


#include "D:/desktop/STM32/HAL/STM32F407VET6/BoardTesting/docs/calibration16_records/phase_window_component_major_candidate_20261206/FFT_component_major_candidate.c"


static float samples[FFT_LEN];
static double reference_fit(const float *samples,double f0,double fs,double *amplitude,double *phase,double *dc,double *residual){
    double mat[11][12]={{0}},basis[11],solution[11],original_rhs[11],mean=0.;
    for(unsigned i=0;i<FFT_LEN;i++){
        basis[0]=1.;
        for(int j=0;j<5;j++){double t=2.*D_PI*f0*FFT_PhaseWindow_Result.order[j]*i/fs;basis[2*j+1]=cos(t);basis[2*j+2]=sin(t);}
        for(int j=0;j<11;j++){mat[j][11]+=(double)samples[i]*basis[j];for(int k=j;k<11;k++)mat[j][k]+=basis[j]*basis[k];}
    }
    for(int j=0;j<11;j++){original_rhs[j]=mat[j][11];for(int k=j+1;k<11;k++)mat[k][j]=mat[j][k];}
    for(int j=0;j<11;j++){
        int p=j;for(int k=j+1;k<11;k++)if(fabs(mat[k][j])>fabs(mat[p][j]))p=k;
        if(fabs(mat[p][j])<1e-10)return 1e100;
        if(p!=j)for(int k=j;k<12;k++){double t=mat[p][k];mat[p][k]=mat[j][k];mat[j][k]=t;}
        for(int k=j+1;k<11;k++){double f=mat[k][j]/mat[j][j];for(int z=j;z<12;z++)mat[k][z]-=f*mat[j][z];}
    }
    for(int j=10;j>=0;j--){double v=mat[j][11];for(int k=j+1;k<11;k++)v-=mat[j][k]*solution[k];solution[j]=v/mat[j][j];}
    *dc=solution[0];for(int j=0;j<5;j++){amplitude[j]=hypot(solution[j*2+1],solution[j*2+2]);phase[j]=atan2(solution[j*2+1],solution[j*2+2]);}
    double energy=0.;
    for(unsigned i=0;i<FFT_LEN;i++){
        double fitted=*dc;
        for(int j=0;j<5;j++)fitted+=amplitude[j]*sin(2.*D_PI*f0*FFT_PhaseWindow_Result.order[j]*i/fs+phase[j]);
        double e=(double)samples[i]-fitted;if(residual)residual[i]=e;energy+=e*e;mean+=e;
    }
    return energy/FFT_LEN;
}

int main(int argc,char **argv){
    if(argc!=2)return 2;
    FILE *f=fopen(argv[1],"rb");if(!f)return 3;
    if(fread(samples,sizeof(float),FFT_LEN,f)!=FFT_LEN)return 4;fclose(f);
    FFT_Init();CurrentMeasurementMode=MEASUREMENT_MODE_CONVENTIONAL;
    bool ok=FFT_FreqSpec_Process(samples,2000000);
    FFT_PhaseWindow_Process(samples,2000000,10,0);
    FFT_PhaseWindow_ObserveFullFrame(ok,samples,2000000,10,30);
    float a[5],p[5],res;
    if(!FFT_PhaseWindowState.active || !FFT_PhaseWindow_Project(samples,a,p,&res))return 5;
    double da[5],dp[5],ddc;reference_fit(samples,FFT_PhaseWindow_Result.raw_fundamental_hz,2000000.,da,dp,&ddc,NULL);
    double h1=0; for(int j=0;j<FFT_CalibrationRawResult.peak_count;j++)if(FFT_CalibrationRawResult.harmonic_order[j]==1)h1=FFT_CalibrationRawResult.phase_rad[j];
    printf("{\"state_bytes\":%u,\"result_bytes\":%u,\"residual_mv\":%.9g,\"components\":[",(unsigned)sizeof(FFT_PhaseWindowState),(unsigned)sizeof(FFT_PhaseWindow_Result),(double)res);
    for(unsigned i=0;i<FFT_PhaseWindow_Result.count;i++){
        unsigned h=FFT_PhaseWindow_Result.order[i],j=0;
        for(;j<FFT_CalibrationRawResult.peak_count;j++)if(FFT_CalibrationRawResult.harmonic_order[j]==h)break;
        double old=(FFT_CalibrationRawResult.phase_rad[j]-h*h1)*180./D_PI;
        double now=(p[i]-h*p[0])*180./D_PI;
        double e=fmod(now-old+540.,360.)-180.;
        double derr=fmod((p[i]-h*p[0]-(dp[i]-h*dp[0]))*180./D_PI+540.,360.)-180.;
        if(i)printf(",");printf("{\"h\":%u,\"phase_difference_deg\":%.9g,\"amplitude_difference_mv\":%.9g,\"minus_double_phase_deg\":%.9g}",h,e,(double)a[i]-FFT_CalibrationRawResult.magnitude_mv[j],derr);
    }
    printf("]}\n");return 0;
}

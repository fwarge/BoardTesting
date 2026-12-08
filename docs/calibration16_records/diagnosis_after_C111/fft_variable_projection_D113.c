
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


static float data_samples[FFT_LEN];
static double residual_samples[FFT_LEN];
static const int hs[5]={1,2,5,9,16};
static const double expected_phase[5]={0,45,135,225,315};
static double wrap_phase(double x){x=fmod(x+180.,360.);if(x<0)x+=360.;return x-180.;}
static double reference_fit(const float *samples,double f0,double fs,double *amplitude,double *phase,double *dc,double *residual){
    double mat[11][12]={{0}},basis[11],solution[11],original_rhs[11],mean=0.;
    for(unsigned i=0;i<FFT_LEN;i++){
        basis[0]=1.;
        for(int j=0;j<5;j++){double t=2.*D_PI*f0*hs[j]*i/fs;basis[2*j+1]=cos(t);basis[2*j+2]=sin(t);}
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
        for(int j=0;j<5;j++)fitted+=amplitude[j]*sin(2.*D_PI*f0*hs[j]*i/fs+phase[j]);
        double e=(double)samples[i]-fitted;if(residual)residual[i]=e;energy+=e*e;mean+=e;
    }
    return energy/FFT_LEN;
}
int main(int argc,char **argv){
    if(argc<4)return 2;
    FILE *in=fopen(argv[1],"rb");if(!in)return 3;
    if(fread(data_samples,sizeof(float),FFT_LEN,in)!=FFT_LEN)return 4;fclose(in);
    int centered=atoi(argv[2]);double input_mean=0.;
    for(unsigned i=0;i<FFT_LEN;i++)input_mean+=data_samples[i];input_mean/=FFT_LEN;
    if(centered)for(unsigned i=0;i<FFT_LEN;i++)data_samples[i]-=(float)input_mean;
    FFT_Init();CurrentMeasurementMode=MEASUREMENT_MODE_CONVENTIONAL;FFT_50OhmCalibrationFactor=1.;
    bool valid=FFT_FreqSpec_Process(data_samples,2000000);
    double raw_f0=FFT_CalibrationRawResult.fundamental_freq_hz;
    double a[5],p[5],dc,noise=reference_fit(data_samples,raw_f0,2000000.,a,p,&dc,residual_samples);

    double lo=raw_f0-10.,hi=raw_f0+10.,gr=.6180339887498948482;
    double x1=hi-gr*(hi-lo),x2=lo+gr*(hi-lo),oa[5],op[5],odc;
    double e1=reference_fit(data_samples,x1,2000000.,oa,op,&odc,NULL);
    double e2=reference_fit(data_samples,x2,2000000.,oa,op,&odc,NULL);
    for(int iteration=0;iteration<30;iteration++){
        if(e1<e2){hi=x2;x2=x1;e2=e1;x1=hi-gr*(hi-lo);e1=reference_fit(data_samples,x1,2000000.,oa,op,&odc,NULL);}
        else{lo=x1;x1=x2;e1=e2;x2=lo+gr*(hi-lo);e2=reference_fit(data_samples,x2,2000000.,oa,op,&odc,NULL);}
    }
    double optimized_f0=e1<e2?x1:x2;
    double optimized_noise=reference_fit(data_samples,optimized_f0,2000000.,oa,op,&odc,NULL);

    printf("{\"valid\":%s,\"count\":%u,\"centered\":%d,\"raw_fundamental_hz\":%.12g,\"output_fundamental_hz\":%.12g,\"reference_dc_mv\":%.12g,\"reference_residual_rms_mv\":%.12g,\"components\":[",valid&&FFT_CalibrationFrameResult.valid?"true":"false",FFT_CalibrationFrameResult.peak_count,centered,raw_f0,(double)FFT_CalibrationFrameResult.fundamental_freq_hz,dc,sqrt(noise));
    unsigned c=0;double raw_phi1=0.;
    for(unsigned j=0;j<FFT_CalibrationRawResult.peak_count;j++)if(FFT_CalibrationRawResult.harmonic_order[j]==1)raw_phi1=FFT_CalibrationRawResult.phase_rad[j];
    for(unsigned j=0;j<5;j++){
        unsigned r=FFT_CalibrationRawResult.peak_count,s=FFT_CalibrationFrameResult.peak_count;
        for(unsigned k=0;k<FFT_CalibrationRawResult.peak_count;k++)if(FFT_CalibrationRawResult.harmonic_order[k]==hs[j])r=k;
        for(unsigned k=0;k<FFT_CalibrationFrameResult.peak_count;k++)if(FFT_CalibrationFrameResult.every_peak_harmonic_order[k]==hs[j])s=k;
        if(r==FFT_CalibrationRawResult.peak_count||s==FFT_CalibrationFrameResult.peak_count)continue;
        double rawtheta=wrap_phase((FFT_CalibrationRawResult.phase_rad[r]-hs[j]*raw_phi1)*180./D_PI);
        double ref=wrap_phase((p[j]-hs[j]*p[0])*180./D_PI);
        if(c++)printf(",");
        printf("{\"order\":%d,\"raw_peak_mv\":%.12g,\"raw_relative_phase_deg\":%.12g,\"calibrated_relative_phase_deg\":%.12g,\"calibrated_phase_error_deg\":%.12g,\"double_reference_peak_mv\":%.12g,\"double_reference_relative_phase_deg\":%.12g,\"single_minus_double_phase_deg\":%.12g}",hs[j],(double)FFT_CalibrationRawResult.magnitude_mv[r],rawtheta,(double)FFT_CalibrationFrameResult.every_peak_phase_deg[s],wrap_phase(FFT_CalibrationFrameResult.every_peak_phase_deg[s]-expected_phase[j]),a[j],ref,wrap_phase(rawtheta-ref));
    }

    printf("],\"frequency_optimized\":{\"frequency_hz\":%.12g,\"residual_rms_mv\":%.12g,\"components\":[",optimized_f0,sqrt(optimized_noise));
    for(int j=0;j<5;j++){
        if(j)printf(",");
        printf("{\"order\":%d,\"peak_mv\":%.12g,\"relative_phase_deg\":%.12g}",hs[j],oa[j],wrap_phase((op[j]-hs[j]*op[0])*180./D_PI));
    }
    printf("]},\"residual_cohorts\":{");

    for(int group=2;group<=6;group++){
        if(group!=2&&group!=3&&group!=6)continue;
        double sums[6]={0},squares[6]={0};int counts[6]={0};
        for(unsigned i=0;i<FFT_LEN;i++){int k=i%group;counts[k]++;sums[k]+=residual_samples[i];squares[k]+=residual_samples[i]*residual_samples[i];}
        if(group!=2)printf(",");
        printf("\"%d\":[",group);
        for(int k=0;k<group;k++){if(k)printf(",");double m=sums[k]/counts[k];printf("{\"count\":%d,\"mean_mv\":%.12g,\"std_mv\":%.12g}",counts[k],m,sqrt(fmax(0.,squares[k]/counts[k]-m*m)));}
        printf("]");
    }
    double fourth=0.,maximum=0.;
    for(unsigned i=0;i<FFT_LEN;i++){double v=residual_samples[i];fourth+=v*v*v*v;if(fabs(v)>maximum)maximum=fabs(v);}
    printf("},\"residual_kurtosis\":%.12g,\"maximum_residual_mv\":%.12g,\"residual_lag_correlation\":[",fourth/FFT_LEN/(noise*noise),maximum);
    for(int lag=1;lag<=8;lag++){double cross=0.;for(unsigned i=lag;i<FFT_LEN;i++)cross+=residual_samples[i]*residual_samples[i-lag];if(lag>1)printf(",");printf("%.12g",cross/((FFT_LEN-lag)*noise));}
    printf("]}\n");
    if(!centered && strcmp(argv[3],"-")!=0){
        FILE *f=fopen(argv[3],"wb");if(!f)return 6;
        fprintf(f,"frequency_nominal_hz,raw_hann_peak_mv,residual_hann_peak_mv\n");
        float raw_work[FFT_LEN],res_work[FFT_LEN],raw_out[FFT_LEN],res_out[FFT_LEN];
        for(unsigned i=0;i<FFT_LEN;i++){float w=(float)(.5-.5*cos(2.*D_PI*i/FFT_LEN));raw_work[i]=(data_samples[i]-(float)input_mean)*w;res_work[i]=(float)residual_samples[i]*w;}
        arm_rfft_fast_f32(&FFT_RFFT_Instance,raw_work,raw_out,0);arm_rfft_fast_f32(&FFT_RFFT_Instance,res_work,res_out,0);
        for(unsigned k=1;k<FFT_LEN/2;k++){double rawmag=hypot(raw_out[2*k],raw_out[2*k+1])*4./FFT_LEN;double resmag=hypot(res_out[2*k],res_out[2*k+1])*4./FFT_LEN;fprintf(f,"%.12g,%.12g,%.12g\n",2000000.*k/FFT_LEN,rawmag,resmag);}
        fclose(f);
    }
    return 0;
}

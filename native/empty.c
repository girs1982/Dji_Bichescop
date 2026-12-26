#define _GNU_SOURCE
#include <complex.h>
#include <fftw3.h>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <turbofec/rate_match.h>
#include <turbofec/turbo.h>
#define FFT 1024
static int crc16_ok(const unsigned char *p) {
    unsigned crc=0x3692;
    for(int i=0;i<110;i++){crc^=p[i];for(int j=0;j<8;j++)crc=(crc>>1)^((crc&1)?0x8408:0);}
    return crc==(p[110]|(unsigned)p[111]<<8);
}
static int crc24_ok(const unsigned char *p) {
    unsigned c=0;
    for(int i=0;i<176;i++){c^=(unsigned)p[i]<<16;for(int j=0;j<8;j++)c=(c<<1)^(c&0x800000?0x1864cfb:0);}
    return (c&0xffffff)==0;
}
static int turbo_decode(const int8_t *soft,unsigned char *out) {
    static struct tdecoder *dec;
    static struct lte_rate_matcher *match;
    if(!dec&&!(dec=alloc_tdec()))return 0;
    if(!match&&!(match=lte_rate_matcher_alloc()))return 0;
    signed char e[7200],y[3][1412];
    memcpy(e,soft,sizeof e);
    struct lte_rate_matcher_io io={1412,7200,{y[0],y[1],y[2]},e};
    return !lte_rate_match_rv(match,&io,0)&&!lte_turbo_decode(dec,1408,8,out,y[0],y[1],y[2]);
}
static double zc_corr(const float complex *x,int root) {
    static float complex in[FFT],out[FFT];
    static fftwf_plan plan;
    if(!plan)plan=fftwf_plan_dft_1d(FFT,(fftwf_complex*)in,(fftwf_complex*)out,FFTW_FORWARD,FFTW_ESTIMATE);
    if(!plan)return 0;
    memcpy(in,x,sizeof in); fftwf_execute(plan);
    static double complex refs[2][601];
    double complex *ref=refs[root==147];
    if(!ref[0])for(int k=0;k<601;k++)ref[k]=cexp(I*M_PI*root*k*(k+1)/601.0);
    double dot_re=0,dot_im=0,ey=0,er=0;
    for(int k=0;k<601;k++)if(k!=300){
        float complex y=out[(k-300+FFT)%FFT];
        double complex r=ref[k];
        double complex d=(double complex)y*r;
        dot_re+=creal(d); dot_im+=cimag(d); ey+=creal(y)*creal(y)+cimag(y)*cimag(y); er+=creal(r)*creal(r)+cimag(r)*cimag(r);
    }
    return ey>0&&er>0?sqrt(dot_re*dot_re+dot_im*dot_im)/sqrt(ey*er):0;
}
static void gold(unsigned char *g) {
    unsigned char a[8831]={1},b[8831]={0};
    for(int i=0;i<32;i++)b[i]=(0x12345678u>>i)&1;
    for(int i=0;i<8800;i++){a[i+31]=a[i+3]^a[i];b[i+31]=b[i+3]^b[i+2]^b[i+1]^b[i];}
    for(int i=0;i<7200;i++)g[i]=a[i+1600]^b[i+1600];
}
int empty_frame(const float complex *x,size_t n,size_t cp,unsigned char out[176]) {
    ptrdiff_t z=0; double best=0;
    /* Prefix detector can lock on symbol 0 or 1. */
    for(int sym=2;sym<=3;sym++)for(int delta=-64;delta<=64;delta++){
        ptrdiff_t at=(ptrdiff_t)cp+80+sym*1096+delta;
        if(at<3368||at+6512>(ptrdiff_t)n)continue;
        double c=zc_corr(x+at,600); if(c>best){best=c;z=at;}
    }
    if(best<0.45||zc_corr(x+z+2192,147)<0.4)return 0;
    float complex s[9880]; memcpy(s,x+z-3368,sizeof s);
    float complex mean=0; for(int i=0;i<9880;i++)mean+=s[i]; mean/=9880;
    for(int i=0;i<9880;i++)s[i]-=mean;
    int off[9]; for(int i=0;i<9;i++)off[i]=80+i*1096+(i==8?8:0);
    double complex acc=0;
    for(int i=0;i<9;i++)for(int k=0;k<60;k++)acc+=(double complex)s[off[i]+964+k]*conjf(s[off[i]-60+k]);
    float rot=carg(acc)/FFT;
    for(int i=0;i<9880;i++)s[i]*=cexpf(-I*rot*i);
    int bin[600],t=0; for(int k=0;k<601;k++)if(k!=300)bin[t++]=(k-300+FFT)%FFT;
    float complex Y[9][600];
    static float complex in[FFT],spec[FFT];
    static fftwf_plan plan;
    if(!plan)plan=fftwf_plan_dft_1d(FFT,(fftwf_complex*)in,(fftwf_complex*)spec,FFTW_FORWARD,FFTW_ESTIMATE);
    if(!plan)return 0;
    for(int i=0;i<9;i++){memcpy(in,s+off[i],sizeof in);fftwf_execute(plan);for(int k=0;k<600;k++)Y[i][k]=spec[bin[k]];}
    float complex h[2][600],H[2][600];
    for(int p=0;p<2;p++){int j=0;for(int k=0;k<601;k++)if(k!=300){
        h[p][j]=Y[p?5:3][j]*cexpf(I*(float)M_PI*(p?147:600)*k*(k+1)/601.0f); j++;
    }}
    for(int p=0;p<2;p++)for(int i=0;i<600;i++){float complex a=0;for(int j=i-4;j<=i+4;j++)if(j>=0&&j<600)a+=h[p][j];H[p][i]=a/9;}
    double complex dot=0; for(int i=0;i<600;i++)dot+=(double complex)H[1][i]*conjf(H[0][i]);
    float turn=carg(dot)/2;
    static unsigned char g[7200]; static int ready; if(!ready){gold(g);ready=1;}
    static const int data[]={1,2,4,6,7,8};
    for(int phase=0;phase<4;phase++){
        int8_t soft[7200]; int nsoft=0;
        float complex twist=cexpf(I*phase*(float)M_PI/2);
        for(int ds=0;ds<6;ds++)for(int k=0;k<600;k++){
            float complex q=Y[data[ds]][k]/H[0][k]*cexpf(-I*turn*(data[ds]-3))*twist;
            float bit[2]={-cimagf(q),crealf(q)};
            for(int b=0;b<2;b++,nsoft++){
                float v=bit[b]*(g[nsoft]?-16.0f:16.0f);
                soft[nsoft]=(int8_t)(v>40?40:v<-40?-40:v);
            }
        }
        // Dump pre-gold soft bits if requested
        static FILE* dumpf=(FILE*)0; static int dumpcount=0;
        const char* df=getenv("DUMP_SOFT");
        if(df&&!dumpf){dumpf=fopen(df,"wb");}
        if(dumpf&&dumpcount<1){fwrite(soft,1,7200,dumpf);dumpcount++;}
        if(!turbo_decode(soft,out))continue;
        if(out[0]==0x6d&&out[1]==0x10&&out[2]==3&&crc24_ok(out)&&crc16_ok(out))return 1;
    }
    return 0;
}

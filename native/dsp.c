#include "droneid.h"
#include <fftw3.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#define PI 3.14159265358979323846
#define RATE 15360000.0
#define FFT 1024
#define CARR 601
struct droneid_decoder {
    double rate;
    int legacy;
    uint64_t frequency;
    droneid_stats stats;
    float complex *in,*out;
    float hann64[64],hann256[256];
    double complex zc[601];
    fftwf_plan fft,small,welch;
    unsigned char gold[7200];
    /* ponytail: last 32 payloads, at most 1s; increase if overlap spans more. */
    struct { unsigned char payload[112]; uint64_t frequency,expires; } recent[32];
    uint64_t samples;
    unsigned recent_count,recent_next;
};
static float complex interp(const float complex *x,size_t n,double t) {
    if(t<=0) return x[0];
    if(t>=(double)(n-1)) return x[n-1];
    size_t i=(size_t)t; return x[i]+(x[i+1]-x[i])*(float)(t-i);
}
droneid_decoder *droneid_create(double rate,int legacy) {
    if(!isfinite(rate)||rate<RATE||rate>200e6) {errno=EINVAL;return NULL;}
    droneid_decoder *d=calloc(1,sizeof(*d)); if(!d)return NULL;
    d->rate=rate; d->legacy=!!legacy;
    for(int j=0;j<64;j++)d->hann64[j]=(float)(0.5-0.5*cos(2*PI*j/64));
    for(int j=0;j<256;j++)d->hann256[j]=(float)(0.5-0.5*cos(2*PI*j/256));
    for(int k=0;k<601;k++)d->zc[k]=cexp(-I*PI*600*k*(k+1)/601.0);
    d->in=fftwf_malloc(2048*sizeof(*d->in)); d->out=fftwf_malloc(2048*sizeof(*d->out));
    if(!d->in||!d->out) {droneid_destroy(d);return NULL;}
    d->fft=fftwf_plan_dft_1d(FFT,(fftwf_complex*)d->in,(fftwf_complex*)d->out,FFTW_FORWARD,FFTW_ESTIMATE);
    d->small=fftwf_plan_dft_1d(64,(fftwf_complex*)d->in,(fftwf_complex*)d->out,FFTW_FORWARD,FFTW_ESTIMATE);
    d->welch=fftwf_plan_dft_1d(2048,(fftwf_complex*)d->in,(fftwf_complex*)d->out,FFTW_FORWARD,FFTW_ESTIMATE);
    if(!d->fft||!d->small||!d->welch) {droneid_destroy(d);return NULL;}
    unsigned char a[8831]={1},b[8831]={0};
    for(int i=0;i<32;i++) b[i]=(0x12345678u>>i)&1;
    for(int i=0;i<8800;i++){a[i+31]=a[i+3]^a[i];b[i+31]=b[i+3]^b[i+2]^b[i+1]^b[i];}
    for(int i=0;i<7200;i++)d->gold[i]=a[i+1600]^b[i+1600];
    return d;
}
void droneid_destroy(droneid_decoder *d) {
    if(!d)return;
    if(d->fft)fftwf_destroy_plan(d->fft);
    if(d->small)fftwf_destroy_plan(d->small);
    if(d->welch)fftwf_destroy_plan(d->welch);
    fftwf_free(d->in);fftwf_free(d->out);free(d);
}
droneid_stats droneid_get_stats(const droneid_decoder *d) {return d?d->stats:(droneid_stats){0};}
static unsigned u16(const unsigned char *p){return p[0]|(unsigned)p[1]<<8;}
static int i16(const unsigned char *p){return (int16_t)u16(p);}
static uint32_t u32(const unsigned char *p){return u16(p)|(uint32_t)u16(p+2)<<16;}
static double coord(const unsigned char *p){return (int32_t)u32(p)/174533.0;}
static void strjson(const unsigned char *p,size_t n) {
    putchar('"');for(size_t i=0;i<n&&p[i];i++) {
        if(p[i]=='"'||p[i]=='\\')printf("\\%c",p[i]);
        else if(p[i]<32||p[i]>=127)printf("\\u%04x",p[i]);else putchar(p[i]);
    }putchar('"');
}
static void frame_hex(const unsigned char *p,size_t n){
    printf(",\"frame_hex\":\"");
    for(size_t i=0;i<n;i++)printf("%02x",p[i]);
    putchar('"');
}
int empty_frame(const float complex *,size_t,size_t,unsigned char *);
static int emit_empty(droneid_decoder *d,const unsigned char *p) {
    for(unsigned i=0;i<d->recent_count;i++)
        if(d->recent[i].expires>d->samples && d->recent[i].frequency==d->frequency && !memcmp(d->recent[i].payload,p,112))return 0;
    memcpy(d->recent[d->recent_next].payload,p,112);
    d->recent[d->recent_next].frequency=d->frequency;
    d->recent[d->recent_next].expires=d->samples+(uint64_t)d->rate;
    d->recent_next=(d->recent_next+1)%32;
    if(d->recent_count<32)d->recent_count++;
    printf("{\"frequency\":%llu,\"version\":%u,\"sequence_number\":%u,\"state_info\":%u,\"device_type\":%u,\"serial_number\":",
           (unsigned long long)d->frequency,p[2],u16(p+3),u16(p+5),p[67]);
    strjson(p+7,16);
    if(!memcmp(p+7,(unsigned char[103]){0},103))printf(",\"note\":\"1001\"");
    printf(",\"pkt_len\":%u,\"unk\":%u,\"crc16\":\"%04x\",\"crc24a\":\"%02x%02x%02x\"",
           p[0],p[1],u16(p+110),p[173],p[174],p[175]);
    /* V3: show offsets, not unverified V2 telemetry or map positions. */
    for(int i=23;i<=27;i+=4)printf(",\"raw_i32_%d\":%d",i,(int32_t)u32(p+i));
    for(int i=31;i<=41;i+=2)printf(",\"raw_i16_%d\":%d",i,i16(p+i));
    printf(",\"raw_u64_43\":\"%llu\"",(unsigned long long)(u32(p+43)|(uint64_t)u32(p+47)<<32));
    for(int i=51;i<=63;i+=4)printf(",\"raw_i32_%d\":%d",i,(int32_t)u32(p+i));
    frame_hex(p,176);
    puts(",\"coordinates_valid\":false,\"crc_valid\":true}");
    d->stats.packets++;
    return 1;
}
static void output(droneid_decoder *d,const unsigned char *p) {
    printf("{\"frequency\":%llu,\"pkt_len\":%u,\"unk\":%u,\"version\":%u,\"sequence_number\":%u,\"state_info\":%u,\"serial_number\":",(unsigned long long)d->frequency,p[0],p[1],p[2],u16(p+3),u16(p+5));
    strjson(p+7,16);
    printf(",\"longitude\":%.8f,\"latitude\":%.8f,\"altitude\":%.2f,\"height\":%.2f,\"v_north\":%d,\"v_east\":%d,\"v_up\":%d,\"d_1_angle\":%d,\"gps_time\":%llu,\"app_lat\":%.8f,\"app_lon\":%.8f,\"longitude_home\":%.8f,\"latitude_home\":%.8f,\"device_type\":%u,\"uuid_len\":%u,\"uuid\":",coord(p+23),coord(p+27),i16(p+31)/3.281,i16(p+33)/3.281,i16(p+35),i16(p+37),i16(p+39),i16(p+41),(unsigned long long)(u32(p+43)|(uint64_t)u32(p+47)<<32),coord(p+51),coord(p+55),coord(p+59),coord(p+63),p[67],p[68]);
    strjson(p+69,20);frame_hex(p,91);
    printf(",\"crc-packet\":\"%04x\",\"crc-calculated\":\"%04x\",\"crc_valid\":true}\n",u16(p+89),u16(p+89));
}
/* 0: bad CRC, 1: emitted, 2: valid duplicate (stop CFO search). */
static int extract(droneid_decoder *d,float complex sy[9][601]) {
    static const int map[4][4]={{2,3,1,0},{0,2,3,1},{1,0,2,3},{3,1,0,2}};
    static const int perm[32]={0,16,8,24,4,20,12,28,2,18,10,26,6,22,14,30,1,17,9,25,5,21,13,29,3,19,11,27,7,23,15,31};
    unsigned char bits[7200],p[177];
    for(int phase=0;phase<4;phase++) {
        int n=0;
        for(int s=d->legacy?0:1;s<(d->legacy?8:9);s++) {
            if(s==3-d->legacy||s==5-d->legacy)continue;
            for(int k=0;k<601;k++)if(k!=300) {
                float complex z=sy[s][k]; int q=crealf(z)>=0?(cimagf(z)>=0?0:1):(cimagf(z)<0?2:3);
                int v=map[phase][q]; bits[n++]=v&1;bits[n++]=(v>>1)&1;
            }
        }
        if(n!=7200)return 0;
        for(int i=0;i<n;i++)bits[i]^=d->gold[i];
        memset(p,0,sizeof(p));int pos=0;
        for(int col=0;col<32;col++)for(int row=0;row<45;row++) {
            int out=row*32+perm[col]-28;
            if(out<0)continue;
            int bit=bits[(4148+pos++)%7200];
            if(out<1412)p[out/8]|=bit<<(7-out%8);
        }
        if(p[0]!=88||p[1]!=16)continue;
        unsigned crc=0x3692;
        for(int i=0;i<89;i++){crc^=p[i];for(int j=0;j<8;j++)crc=(crc>>1)^((crc&1)?0x8408:0);}
        if(crc==u16(p+89)) {
            for(unsigned i=0;i<d->recent_count;i++)
                if(d->recent[i].expires>d->samples && d->recent[i].frequency==d->frequency && !memcmp(d->recent[i].payload,p,91))return 2;
            memcpy(d->recent[d->recent_next].payload,p,91);
            d->recent[d->recent_next].frequency=d->frequency;
            d->recent[d->recent_next].expires=d->samples+(uint64_t)d->rate;
            d->recent_next=(d->recent_next+1)%32;
            if(d->recent_count<32)d->recent_count++;
            output(d,p);d->stats.packets++;return 1;
        }
    }
    return 0;
}
static void symbol(droneid_decoder *d,const float complex *x,size_t n,int start,double offset,float complex *out) {
    for(int k=0;k<FFT;k++)d->in[k]=interp(x,n,start+k+offset);
    fftwf_execute(d->fft);
    for(int k=0;k<CARR;k++)out[k]=d->out[(k+FFT-300)%FFT];
}
int droneid_decode_packet(droneid_decoder *d,const float complex *x,size_t n) {
    if(!d||!x||n<8800||n>100000){errno=EINVAL;return -1;}
    float max=0;for(size_t i=0;i<n;i++){float re=crealf(x[i]),im=cimagf(x[i]);float v=sqrtf(re*re+im*im);if(!isfinite(v))return 0;if(v>max)max=v;}
    if(max==0)return 0;
    size_t nr=n-FFT-80+1;
    float *power=malloc(nr*sizeof(*power));float complex *ac=malloc(nr*sizeof(*ac));
    float complex *y=malloc(n*sizeof(*y));
    if(!power||!ac||!y){free(power);free(ac);free(y);return -1;}
    double complex sum=0;
    for(int j=0;j<80;j++)sum+=(double complex)x[j+FFT]*conjf(x[j]);
    for(size_t i=0;i<nr;i++){
        ac[i]=sum;power[i]=sqrt(creal(sum)*creal(sum)+cimag(sum)*cimag(sum))/(max*max);
        if(i+1<nr)sum+=(double complex)x[i+FFT+80]*conjf(x[i+80])-(double complex)x[i+FFT]*conjf(x[i]);
    }
    /* scipy find_peaks(distance=1000): suppress smaller nearby peaks first. */
    size_t start=nr;
    for(size_t i=1;i+1<nr;i++)if(power[i]>1&&power[i]>power[i-1]&&power[i]>=power[i+1]) {
        size_t lo=i>999?i-999:0,hi=i+1000<nr?i+1000:nr;int keep=1;
        for(size_t j=lo;j<hi;j++)if(power[j]>power[i]){keep=0;break;}
        if(keep){start=i;break;}
    }
    if(start==nr){free(power);free(ac);free(y);return 0;}
    double ffo=RATE/(2*PI*FFT)*cargf(ac[start]);
    size_t m=n-start;
    free(power);free(ac);
    /* CP phase measures CFO modulo one subcarrier (15 kHz). Welch edge
       quantization can cross that half-bin boundary; resolve adjacent aliases
       against the packet CRC, not the block-dependent coarse estimate. */
    int ns=d->legacy?8:9,zidx=3-d->legacy;
    int zstart=80+zidx*(FFT+72);
    if((size_t)(80+(ns-1)*(FFT+72)+FFT+8)>m){free(y);return 0;}
    for(int alias=0;alias<(d->rate==RATE?7:3);alias++) {
        double correction=ffo+(alias%2?-1:1)*((alias+1)/2)*RATE/FFT;
        for(size_t i=0;i<m;i++)y[i]=x[start+i]/max*cexp(-I*2*PI*correction/RATE*i*(double)m/(m-1));
        double best=1e30,offset=0;float complex tmp[601];
        double coarse=0;
        for(int trial=0;trial<(d->rate==RATE?52:1000);trial++) {
            if(trial==31)coarse=offset;
            double off=d->rate!=RATE?-15+30.0*trial/999:trial<31?trial-15:coarse+(trial-41)*.1;
            symbol(d,y,m,zstart,off,tmp);
            double mean=0,sq=0,prev=0,unwrapped=0;
            for(int k=0;k<601;k++){
                int kk=k==300?301:k;
                double a=carg(d->zc[kk]/tmp[kk]);
                if(k==0)unwrapped=a;else {double delta=a-prev;delta-=2*PI*floor((delta+PI)/(2*PI));unwrapped+=delta;}
                prev=a;mean+=unwrapped;sq+=unwrapped*unwrapped;
            }
            double var=sq/601-(mean/601)*(mean/601);
            if(var<best){best=var;offset=off;}
        }
        float complex sy[9][601];
        for(int s=0;s<ns;s++)symbol(d,y,m,80+s*(FFT+72)+(s==8?8:0),offset,sy[s]);
        for(int rot=0;rot<(d->rate==RATE?3:1);rot++) {
            if(rot){
                float complex turn=cexp(I*(rot==1?PI/8:-PI/4));
                for(int s=0;s<ns;s++)for(int k=0;k<601;k++)sy[s][k]*=turn;
            }
            int result=extract(d,sy);if(result){free(y);return result==1;}
        }
    }
    d->stats.crc_failures++;
    free(y);return 0;
}
/* Welch uses scipy defaults: 256-point periodic Hann, 50% overlap, 2048 FFT. */
static int center(droneid_decoder *d,const float complex *x,size_t n,double *offset) {
    double p[2048]={0};int segments=0;
    for(size_t i=0;i+256<=n;i+=128){
        float complex mean=0;for(int j=0;j<256;j++)mean+=x[i+j]/256.0f;
        memset(d->in,0,2048*sizeof(*d->in));
        for(int j=0;j<256;j++)d->in[j]=(x[i+j]-mean)*d->hann256[j];
        fftwf_execute(d->welch);segments++;
        for(int j=0;j<2048;j++){float complex v=d->out[(j+1024)%2048];p[j]+=crealf(v)*crealf(v)+cimagf(v)*cimagf(v);}
    }
    if(!segments)return 0;
    double avg=0;for(int j=0;j<2048;j++)avg+=p[j]/2048;
    for(int j=1014;j<1034;j++)p[j]=1.1*avg;
    double threshold=0;for(int j=0;j<2048;j++)threshold+=p[j]/2048;
    for(int j=0;j<2048;){if(p[j]<=threshold){j++;continue;}int first=j;while(j<2048&&p[j]>threshold)j++;int last=j-1;double bw=(last-first)*d->rate/2048;
        if(bw>8e6&&bw<11e6){*offset=((first+last)/2.0-1024)*d->rate/2048;return 1;}
    }return 0;
}
static int burst(droneid_decoder *d,const float complex *x,size_t n) {
    d->stats.candidates++;
    double cfo;if(!center(d,x,n,&cfo))return 0;
    size_t m=(size_t)ceil(n*RATE/d->rate);
    if(m>100000)return 0;
    float complex *shift=malloc(n*sizeof(*shift)),*y=malloc(m*sizeof(*y));
    if(!shift||!y){free(shift);free(y);return -1;}
    for(size_t i=0;i<n;i++)shift[i]=x[i]*cexp(-I*2*PI*cfo/d->rate*i*(double)n/(n-1));
    for(size_t i=0;i<m;i++)y[i]=interp(shift,n,i*d->rate/RATE);
    int result=droneid_decode_packet(d,y,m);free(shift);free(y);return result;
}
/* At the native sample rate search for repeated cyclic prefixes directly.
 * Subtract the local mean from both windows so DC cannot mimic a prefix. */
static inline double energy(double complex z){return creal(z)*creal(z)+cimag(z)*cimag(z);}
static int prefix_train(const float complex *x){
    int hits=0;
    for(int s=1;s<=7;s++){
        const float complex *w=x+8+s*1096;
        double complex a=0,b=0,c=0;
        double u=0,v=0;
        for(int k=0;k<72;k++){
            double complex p=w[k],q=w[k+FFT];
            a+=p;b+=q;c+=q*conj(p);u+=energy(p);v+=energy(q);
        }
        u-=energy(a)/72;v-=energy(b)/72;
        if(u>1e-10&&v>1e-10&&energy(c-b*conj(a)/72)>.20*u*v)hits++;
        if(s-hits>2)return 0;
    }
    return hits>=5;
}
static int centered(droneid_decoder *d,const float complex *x,size_t n){
    double complex a=0,b=0,c=0;
    double u=0,v=0;
    int valid=0;
    size_t skip=0;
    for(size_t j=0;j+9880<=n+79;j++){
        double complex p=x[j],q=x[j+FFT];
        a+=p;b+=q;c+=q*conj(p);u+=energy(p);v+=energy(q);
        if(j<79)continue;
        size_t i=j-79;
        double ea=u-energy(a)/80,eb=v-energy(b)/80;
        if(i>=skip && ea>1e-10 && eb>1e-10 && energy(c-b*conj(a)/80)>.32*ea*eb && prefix_train(x+i)){
            /* A narrowband interferer correlates outside the prefix too. */
            double complex off=0;
            double e1=0,e2=0;
            for(size_t k=i+240;k<i+320;k++){
                double complex l=x[k]-a/80,r=x[k+FFT]-b/80;
                off+=r*conj(l);e1+=energy(l);e2+=energy(r);
            }
            if(energy(off)>.12*e1*e2){skip=i+32;goto advance;}
            double complex dc=0;
            size_t start=i>256?i-256:0;
            size_t end=i+10136<n?i+10136:n;
            for(size_t k=start;k<i;k++)dc+=x[k];
            if(i>start)dc/=i-start;
            float complex y[10392];
            for(size_t k=start;k<end;k++)y[k-start]=x[k]-dc;
            d->stats.candidates++;
            unsigned char frame[176];
            int r=empty_frame(x,n,i,frame)?emit_empty(d,frame):droneid_decode_packet(d,y,end-start);
            if(r<0)return -1;
            valid+=r;
            skip=i+(r?9850:900);
        }
advance:
        p=x[i];q=x[i+FFT];a-=p;b-=q;c-=q*conj(p);u-=energy(p);v-=energy(q);
    }
    return valid;
}
int droneid_process(droneid_decoder *d,const float complex *x,size_t n,uint64_t frequency) {
    if(!d||(!x&&n)||n>SIZE_MAX/sizeof(*x)){errno=EINVAL;return -1;}
    if(n<64)return 0;
    d->frequency=frequency;
    d->samples+=n;
    if(d->rate==RATE&&!d->legacy)return centered(d,x,n);
    size_t frames=n/32+1;
    float *peaks=calloc(frames,sizeof(*peaks));if(!peaks)return -1;
    double floorpower=0;
    for(size_t t=0;t<frames;t++){
        for(int j=0;j<64;j++){
            ptrdiff_t pos=(ptrdiff_t)(t*32)+j-32;
            float complex v=pos>=0&&(size_t)pos<n?x[pos]:0;
            if(!isfinite(crealf(v))||!isfinite(cimagf(v))){free(peaks);return 0;}
            d->in[j]=v*d->hann64[j];
        }
        fftwf_execute(d->small);
        for(int j=0;j<64;j++){float re=crealf(d->out[j]),im=cimagf(d->out[j]);float a=sqrtf(re*re+im*im);floorpower+=a;if(a>peaks[t])peaks[t]=a;}
    }
    double threshold=1.15*floorpower/(frames*64);
    size_t begin=0;int active=0,valid=0;
    double min=d->legacy?565e-6:630e-6,max=d->legacy?600e-6:665e-6;
    for(size_t t=0;t<frames;t++) {
        int high=peaks[t]>threshold;
        if(high&&!active){begin=t;active=1;}
        if(!high&&active){
            double duration=(t-begin)*32/d->rate;
            if(duration>=min&&duration<=max){
                ptrdiff_t a=((ptrdiff_t)begin-1)*32-(ptrdiff_t)(45e-6*d->rate);
                size_t b=t*32+(size_t)(45e-6*d->rate);if(b>n)b=n;if(a<0)a=0;
                int r=burst(d,x+a,b-(size_t)a);if(r<0){free(peaks);return -1;}valid+=r;
            }active=0;
        }
    }
    free(peaks);return valid;
}

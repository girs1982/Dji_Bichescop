// Synthetic TEST frames, systematic bits only. Same wire format as GILHEM2.
#include <complex.h>
#include <fftw3.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const float pi=3.14159265358979323846f;
static const uint8_t permutation[32]={0,16,8,24,4,20,12,28,2,18,10,26,6,22,14,30,1,17,9,25,5,21,13,29,3,19,11,27,7,23,15,31};
static const uint8_t inverse_mapping[4]={3,2,0,1};
static void little32(uint8_t *p,int32_t value) {
    for(unsigned j=0;j<4;j++)p[j]=(uint32_t)value>>(8*j);
}
int generate(FILE *out,unsigned model,int lat,int lon) {
    if(model>255 || (!lat&&!lon) || lat < -15707970 || lat > 15707970 || lon < -31415940 || lon > 31415940)return 0;
    static int8_t iq[15360000];
    float complex bins[1024];
    fftwf_plan plan=fftwf_plan_dft_1d(1024,bins,bins,FFTW_BACKWARD,FFTW_ESTIMATE);
    if(!plan)return 0;
    uint8_t payload[91]={0};
    payload[0]=88; payload[1]=16; payload[2]=2;
    payload[3]=1;
    if(lat || lon) payload[6]=0x40;  // GPS valid, state bit 14.
    memcpy(payload+7,"TEST-DRONE-0001",14);
    little32(payload+23,lon);little32(payload+27,lat);
    payload[67]=model;
    unsigned crc=0x3692;
    for(unsigned i=0;i<89;++i) {
        crc^=payload[i];
        for(unsigned j=0;j<8;++j) crc=(crc>>1)^((crc&1)?0x8408:0);
    }
    payload[89]=(uint8_t)crc;payload[90]=(uint8_t)(crc>>8);
    uint8_t bits[900]={0};
    unsigned pos=0;
    // Invert decoder's subblock permutation and circular-buffer extraction.
    // ponytail: systematic-only laboratory frame; add turbo parity for full receivers.
    for(unsigned col=0;col<32;++col) for(unsigned row=0;row<45;++row) {
        const int out=(int)(row*32+permutation[col])-28;
        if(out<0) continue;
        const unsigned bit=(4148+pos++)%7200;
        if(out<91*8) bits[bit/8]|=((payload[out/8]>>(7-out%8))&1)<<(bit%8);
    }
    uint32_t a=1,b=0x12345678;
    for(unsigned i=0;i<8800;++i) {
        const unsigned gold=(a^b)&1;
        const unsigned na=((a>>3)^a)&1,nb=((b>>3)^(b>>2)^(b>>1)^b)&1;
        a=(a>>1)|(na<<30);b=(b>>1)|(nb<<30);
        if(i>=1600) bits[(i-1600)/8]^=gold<<((i-1600)%8);
    }
    unsigned cursor=0,dest=1024;
    for(unsigned s=0;s<9;++s) {
        memset(bins,0,sizeof(bins));
        for(unsigned k=0;k<601;++k) {
            if(k==300) continue; // 601-position span, 600 occupied bins, DC null.
            unsigned index=(k+724)&1023;
            if(s==3||s==5) {
                const unsigned root=s==3?600:147;
                const unsigned phase=(root*k*(k+1)/2)%601;
                const float angle=-2*pi*phase/601;
                bins[index]=cexpf(I*angle);
            } else {
                // Symbol zero is synthetic acquisition data, ignored by decoder.
                const unsigned bit=s==0?2*(k<300?k:k-1):cursor;
                const unsigned value=(bits[bit/8]>>(bit%8))&3;
                const unsigned q=inverse_mapping[value];
                bins[index]=(q<2?1:-1)+I*((q==0||q==3)?1:-1);
                if(s!=0) cursor+=2;
            }
        }
        fftwf_execute(plan);
        const unsigned cp=(s==0||s==8)?80:72;
        for(unsigned i=0;i<1024+cp;++i) {
            float complex v=bins[(1024-cp+i)&1023];
            for(unsigned component=0;component<2;++component) {
                const float value=(component?cimagf(v):crealf(v))*0.65f;
                const int rounded=(int)roundf(value);
                iq[2*dest+component]=(int8_t)fmax(-127,fmin(127,rounded));
            }
            ++dest;
        }
    }
    fftwf_destroy_plan(plan);
    return fwrite(iq,1,sizeof(iq),out)==sizeof(iq) && fflush(out)==0;
}

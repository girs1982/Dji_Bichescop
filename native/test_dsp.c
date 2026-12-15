#include "droneid.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
static int replay(droneid_decoder *d,const float complex *x,size_t n,size_t block,size_t overlap,uint64_t frequency) {
    int valid=0;
    for(size_t i=0;i<n;i+=block) {
        size_t tail=i<overlap?i:overlap;
        size_t len=n-i<block?n-i:block;
        int r=droneid_process(d,x+i-tail,tail+len,frequency);assert(r>=0);valid+=r;
    }
    return valid;
}
int main(int argc,char **argv) {
    assert(argc>=3 && argc<=6);
    assert(!droneid_create(0,0));
    assert(!droneid_create(0.0/0.0,0));
    droneid_destroy(NULL);
    FILE *f=fopen(argv[1],"rb"); assert(f);
    assert(!fseek(f,0,SEEK_END)); long bytes=ftell(f); rewind(f);
    int cs8=argc>=4;
    size_t unit=cs8?2:sizeof(float complex);
    assert(bytes>0 && (size_t)bytes%unit==0);
    size_t n=(size_t)bytes/unit;
    float complex *x=malloc(n*sizeof(*x)); assert(x);
    if(cs8) {
        for(size_t i=0;i<n;i++) {
            signed char pair[2]; assert(fread(pair,1,2,f)==2);
            x[i]=(float)pair[0]/128.0f+I*((float)pair[1]/128.0f);
        }
    } else assert(fread(x,sizeof(*x),n,f)==n);
    fclose(f);
    double rate=strtod(argv[2],NULL);
    droneid_decoder *d=droneid_create(rate,0); assert(d);
    assert(droneid_process(d,NULL,0,0)==0);
    assert(droneid_process(d,NULL,64,0)==-1);
    /* Optional block is NEW samples, matching main.c's retained 2ms tail. */
    size_t block=argc>=5?(size_t)strtoull(argv[4],NULL,10):n;
    size_t overlap=argc>=5?(size_t)(rate*0.002):0;
    assert(block>overlap);
    int valid=replay(d,x,n,block,overlap,0);
    droneid_stats stats=droneid_get_stats(d);
    fprintf(stderr,"CRC-valid packets: %d; candidates: %llu; CRC failures: %llu\n",valid,(unsigned long long)stats.candidates,(unsigned long long)stats.crc_failures); assert(valid>0);
    assert(stats.packets==(uint64_t)valid);
    if(argc==6)assert(valid==(int)strtol(argv[5],NULL,10));
    if(overlap) {
        droneid_decoder *whole=droneid_create(rate,0); assert(whole);
        int expected=replay(whole,x,n,n,0,0);
        fprintf(stderr,"Production windows: %d; whole block: %d\n",valid,expected);
        assert(valid==expected);
        droneid_destroy(whole);
    }
    assert(replay(d,x,n,block,overlap,0)==0); /* Replayed overlap emits nothing new. */
    assert(droneid_get_stats(d).packets==(uint64_t)valid);
    assert(replay(d,x,n,block,overlap,1)==valid); /* Same bytes, different tuning. */
    droneid_destroy(d);
    d=droneid_create(rate,0); assert(d);
    assert(replay(d,x,n,block,overlap,0)==valid); /* No cache shared across decoders. */
    for(uint64_t frequency=1;frequency<=32/(unsigned)valid+1;frequency++)
        assert(replay(d,x,n,block,overlap,frequency)==valid);
    assert(replay(d,x,n,block,overlap,0)==valid); /* Cache evicts old data. */
    float complex *silence=calloc((size_t)rate,sizeof(*silence)); assert(silence);
    assert(droneid_process(d,silence,(size_t)rate,0)==0); free(silence);
    assert(replay(d,x,n,block,overlap,0)==valid); /* Unchanged live data expires. */
    droneid_destroy(d); free(x); return 0;
}

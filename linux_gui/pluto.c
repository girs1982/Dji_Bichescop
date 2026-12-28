// libiio 0.x: analogdevicesinc/libiio v0.26 examples/ad9361-iiostream.c
#define _POSIX_C_SOURCE 200809L
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include <ad9361.h>
#include <iio.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../native/droneid.h"

int tx_duration_ok(long seconds);
int tx_timed_out(long seconds, double elapsed);
#define RATE 15360000
#define FREQ 2414500000LL
static long long rx_freq=FREQ;
#define RX_COUNT 131072
#define TX_COUNT 32768

int pluto_decode(droneid_decoder *d,const int16_t *iq,size_t n){
    static float complex x[RX_COUNT];
    if(n>RX_COUNT)return -1;
    for(size_t i=0;i<n;i++)x[i]=(iq[2*i]+I*iq[2*i+1])/2048.f;
    // USB may skip time between refills. Never join discontinuous samples.
    return droneid_process(d,x,n,rx_freq);
}
void pluto_pack(int16_t *dst,const int8_t *src,size_t n){
    for(size_t i=0;i<2*n;i++)dst[i]=(int16_t)src[i]*256;
}
#ifndef PLUTO_TEST
static volatile sig_atomic_t stopped;
static void stop(int sig){(void)sig;stopped=1;}
static double now(void){
    struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec+t.tv_nsec/1e9;
}
static struct iio_context *connect_pluto(const char *uri){
    if(strncmp(uri,"usb:",4)&&strncmp(uri,"ip:",3))return NULL;
    if(strcmp(uri,"usb:"))return iio_create_context_from_uri(uri);
    struct iio_scan_context *scan=iio_create_scan_context("usb",0);
    if(!scan)return NULL;
    struct iio_context_info **info=NULL;
    ssize_t n=iio_scan_context_get_info_list(scan,&info);
    struct iio_context *ctx=NULL;
    if(n==1)ctx=iio_create_context_from_uri(iio_context_info_get_uri(info[0]));
    if(info)iio_context_info_list_free(info);
    iio_scan_context_destroy(scan);
    return ctx;
}
static int number(const char *s,int min,int max){
    char *end;long v=strtol(s,&end,10);
    return !*s||*end||v<min||v>max?-1:(int)v;
}
#define CHECK(call) do{int rc=(call);if(rc<0){fprintf(stderr,"Pluto: %s: %s\n",#call,strerror(-rc));goto done;}}while(0)
int main(int argc,char **argv){
    if(argc!=3&&argc!=4&&argc!=6)return 2;
    int tx=!strcmp(argv[1],"tx");
    if(tx?argc!=6:argc>4||strcmp(argv[1],"rx"))return 2;
    if(argc==4){
        if(!strcmp(argv[3],"2444500000"))rx_freq=2444500000LL;
        else if(strcmp(argv[3],"2414500000"))return 2;
    }
    int seconds=tx?number(argv[3],0,9999999):0,atten=tx?number(argv[4],0,89):0;
    if(!tx_duration_ok(seconds)||atten<0)return 2;
    static int8_t burst[2*TX_COUNT];
    if(tx){
        FILE *f=fopen(argv[5],"rb");
        if(!f){perror("IQ");return 1;}
        size_t bytes=fread(burst,1,sizeof burst,f);fclose(f);
        if(bytes!=sizeof burst){fputs("Incomplete IQ\n",stderr);return 1;}
    }
#ifdef _WIN32
    setvbuf(stdout,NULL,_IONBF,0);
    HANDLE input=GetStdHandle(STD_INPUT_HANDLE);DWORD available;
    if(tx&&!PeekNamedPipe(input,NULL,0,NULL,&available,NULL))return 2;
#else
    setvbuf(stdout,NULL,_IOLBF,0);
#endif
    signal(SIGINT,stop);signal(SIGTERM,stop);
    struct iio_context *ctx=connect_pluto(argv[2]);
    if(!ctx){fputs("PlutoSDR не найден. Проверьте USB или IIO URI.\n",stderr);return 1;}
    int result=1,armed=0;
    struct iio_buffer *buf=NULL;
    droneid_decoder *d=NULL;
    struct iio_channel *lo=NULL;
    CHECK(iio_context_set_timeout(ctx,1500));
    struct iio_device *phy=iio_context_find_device(ctx,"ad9361-phy");
    struct iio_device *dev=iio_context_find_device(ctx,tx?"cf-ad9361-dds-core-lpc":"cf-ad9361-lpc");
    if(!phy||!dev){fputs("Pluto: AD936x not found\n",stderr);goto done;}
    struct iio_channel *rf=iio_device_find_channel(phy,"voltage0",tx);
    lo=iio_device_find_channel(phy,tx?"altvoltage1":"altvoltage0",true);
    struct iio_channel *i=iio_device_find_channel(dev,"voltage0",tx),*q=iio_device_find_channel(dev,"voltage1",tx);
    if(!lo||!rf||!i||!q){fputs("Pluto: missing I/Q channels\n",stderr);goto done;}
    if(tx){
        CHECK(iio_channel_attr_write_bool(lo,"powerdown",true));
        CHECK(iio_channel_attr_write_double(rf,"hardwaregain",-atten));
    }else CHECK(iio_channel_attr_write(rf,"gain_control_mode","slow_attack"));
    CHECK(iio_channel_attr_write(rf,"rf_port_select",tx?"A":"A_BALANCED"));
    CHECK(ad9361_set_bb_rate(phy,RATE));
    CHECK(iio_channel_attr_write_longlong(rf,"rf_bandwidth",12000000));
    CHECK(iio_channel_attr_write_longlong(lo,"frequency",tx?FREQ:rx_freq));
    long long rate;
    CHECK(iio_channel_attr_read_longlong(rf,"sampling_frequency",&rate));
    if(rate!=RATE){fprintf(stderr,"Pluto: unexpected rate %lld\n",rate);goto done;}
    iio_channel_enable(i);iio_channel_enable(q);
    buf=iio_device_create_buffer(dev,tx?TX_COUNT:RX_COUNT,false);
    if(!buf){perror("Pluto buffer");goto done;}
    if(iio_buffer_step(buf)!=4||iio_device_get_sample_size(dev)!=4){fputs("Pluto: unsupported IQ layout\n",stderr);goto done;}
    if(!tx){d=droneid_create(RATE,0);if(!d)goto done;}
    double start=now(),report=start;
    unsigned long long samples=0;
    while(!stopped){
#ifdef _WIN32
        if(GetFileType(input)==FILE_TYPE_PIPE && !PeekNamedPipe(input,NULL,0,NULL,&available,NULL))break;
#endif
        if(!tx){
            int bytes=iio_buffer_refill(buf);
            if(stopped)break;
            CHECK(bytes);
            if(bytes!=4*RX_COUNT){fputs("Pluto: short refill\n",stderr);goto done;}
        }
        char *p=iio_buffer_first(buf,i);
        if(!p||p!=iio_buffer_start(buf)||p+2!=iio_buffer_first(buf,q)){
            fputs("Pluto: I/Q order mismatch\n",stderr);goto done;
        }
        if(tx){
            if(tx_timed_out(seconds,now()-start))break;
            pluto_pack((int16_t *)p,burst,TX_COUNT);
            if(!armed){CHECK(iio_channel_attr_write_bool(lo,"powerdown",false));armed=1;}
            if(stopped)break;
            double next=now()+.5;
            int sent=iio_buffer_push(buf);CHECK(sent);
            if(sent!=4*TX_COUNT){fputs("Pluto: short push\n",stderr);goto done;}
            if(seconds)printf("Pluto TEST TX | %.1f / %d s | -%d dB\n",now()-start,seconds,atten);
            else printf("Pluto TEST TX | %.1f / inf | -%d dB\n",now()-start,atten);
            while(!stopped&&now()<next&&!tx_timed_out(seconds,now()-start))nanosleep(&(struct timespec){0,10000000},NULL);
        }else{
            if(pluto_decode(d,(int16_t *)p,RX_COUNT)<0){fputs("Pluto: decoder error\n",stderr);goto done;}
            samples+=RX_COUNT;
            if(now()>=report){
                droneid_stats stats=droneid_get_stats(d);
                printf("Pluto RX | AGC | IQ: %llu | %.2f MS/s | Candidates: %llu | CRC OK: %llu\n",
                    samples,samples/(now()-start+1e-6)/1e6,(unsigned long long)stats.candidates,(unsigned long long)stats.packets);
                report=now()+1;
            }
        }
    }
    result=0;
done:
    if(armed&&iio_channel_attr_write_bool(lo,"powerdown",true)<0){fputs("Pluto: TX powerdown failed\n",stderr);result=1;}
    if(buf)iio_buffer_destroy(buf);
    droneid_destroy(d);iio_context_destroy(ctx);return result;
}
#endif

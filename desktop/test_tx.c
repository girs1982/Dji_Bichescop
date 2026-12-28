/* Standalone bench worker: only accepts output of the synthetic generator. */
#include <libhackrf/hackrf.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned char burst[15360000];
static size_t pos;
static int supply(hackrf_transfer *t){
 size_t n=t->buffer_length,offset=0;
 while(n){size_t m=sizeof burst-pos;if(m>n)m=n;
 memcpy(t->buffer+offset,burst+pos,m);pos=(pos+m)%sizeof burst;n-=m;offset+=m;}
 t->valid_length=t->buffer_length;return 0;
}
#define TRY(x) do{int rc=(x);if(rc){fprintf(stderr,"%s: %s\n",#x,hackrf_error_name(rc));goto done;}}while(0)
int main(int argc,char **argv){
 if(argc!=4||!argv[1][0]||!argv[2][0]||argv[1][strspn(argv[1],"0123456789")]||argv[2][strspn(argv[2],"0123456789")])return 2;
 unsigned long sec=strtoul(argv[1],NULL,10),gain=strtoul(argv[2],NULL,10);
 DWORD avail;HANDLE pipe=GetStdHandle(STD_INPUT_HANDLE);
 if(sec>9999999||gain>47||!PeekNamedPipe(pipe,NULL,0,NULL,&avail,NULL))return 2;
 FILE *f=fopen(argv[3],"rb");if(!f)return 1;
 size_t bytes=fread(burst,1,sizeof burst,f);fclose(f);if(bytes!=sizeof burst)return 1;
 hackrf_device *dev=NULL;int result=1,started=0;
 TRY(hackrf_init());TRY(hackrf_open(&dev));TRY(hackrf_set_amp_enable(dev,0));TRY(hackrf_set_antenna_enable(dev,0));
 TRY(hackrf_set_sample_rate(dev,15360000));TRY(hackrf_set_baseband_filter_bandwidth(dev,12000000));TRY(hackrf_set_freq(dev,2414500000ULL));TRY(hackrf_set_txvga_gain(dev,gain));
 if(!PeekNamedPipe(pipe,NULL,0,NULL,&avail,NULL))goto done;
 TRY(hackrf_start_tx(dev,supply,NULL));started=1;
 ULONGLONG start=GetTickCount64(),report=0;
 while(PeekNamedPipe(pipe,NULL,0,NULL,&avail,NULL)){
  ULONGLONG ms=GetTickCount64()-start;if(sec&&ms>=sec*1000ULL)break;
  if(hackrf_is_streaming(dev)!=HACKRF_TRUE)goto done;
  if(ms>=report){fprintf(stderr,"HackRF TEST TX | %.1f s | %lu dB\n",ms/1000.,gain);report=ms+1000;}
  Sleep(10);
 }
 result=0;
done:
 if(started&&hackrf_stop_tx(dev))result=1;
 if(dev)hackrf_close(dev);hackrf_exit();return result;
}

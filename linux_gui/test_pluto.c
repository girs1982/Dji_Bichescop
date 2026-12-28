#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include "../native/droneid.h"
int pluto_decode(droneid_decoder *,const int16_t *,size_t);
void pluto_pack(int16_t *,const int8_t *,size_t);
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
int main(void){
#ifdef _WIN32
    _setmode(_fileno(stdin),_O_BINARY);
#endif
    int8_t raw[65536];int16_t iq[65536];
    assert(fread(raw,1,sizeof raw,stdin)==sizeof raw);
    pluto_pack(iq,raw,32768);
    for(int i=0;i<65536;i++){
        assert(iq[i]==raw[i]*256);
        iq[i]/=16; /* Pluto RX: signed 12-bit samples in 16-bit words */
    }
    droneid_decoder *d=droneid_create(15360000,0);
    assert(d && pluto_decode(d,iq,32768)==1);
    droneid_destroy(d);
}

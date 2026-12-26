#define _POSIX_C_SOURCE 200809L
#include "droneid.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
int main(void) {
    FILE *in=fopen("../tests/1001_empty.cs8","rb"); assert(in);
    signed char raw[160000]; assert(fread(raw,1,sizeof raw,in)==sizeof raw); fclose(in);
    float complex x[80000];
    for(size_t i=0;i<80000;i++) x[i]=raw[2*i]/128.0f+I*(raw[2*i+1]/128.0f);
    droneid_decoder *d=droneid_create(15360000,0); assert(d);
    FILE *out=tmpfile(); assert(out); assert(dup2(fileno(out),1)>=0);
    int n=droneid_process(d,x,80000,2414500000ULL);
    assert(n==1);
    fflush(stdout); rewind(out);
    char line[4096]={0}; assert(fgets(line,sizeof line,out));
    assert(n==1);
    assert(strstr(line,"\"crc_valid\":true"));
    assert(strstr(line,"\"coordinates_valid\":false"));
    assert(!strstr(line,"\"latitude\":"));
    droneid_destroy(d);
    return 0;
}

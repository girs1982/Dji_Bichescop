#include <assert.h>
#include <stdio.h>
#include <stdint.h>
int generate(FILE *,unsigned,int,int);
int main(void){
    FILE *f=tmpfile();
    assert(f && !generate(f,68,0,0) && !generate(f,68,15707971,1));
    assert(generate(f,68,174533,-174533) && ftell(f)==15360000);
    rewind(f);
    /* Weak CS8 burst, receiver DC offset and deterministic background noise. */
    int8_t buf[65536];
    assert(fread(buf,1,sizeof buf,f)==sizeof buf);
    unsigned seed=42;
    for(size_t i=0;i<sizeof buf;i++){
        seed=1664525u*seed+1013904223u;
        buf[i]=buf[i]/4+(i%2?5:-3)+(int)(seed>>30)-2;
    }
    fclose(f);
    return fwrite(buf,1,sizeof buf,stdout)!=sizeof buf;
}

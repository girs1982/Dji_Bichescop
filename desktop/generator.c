#include <stdio.h>
#include <stdlib.h>
int generate(FILE*,unsigned,int,int);
int main(int argc,char **argv){
 if(argc!=5)return 2;
 FILE *out=fopen(argv[4],"wbx");if(!out)return 1;
 int ok=generate(out,atoi(argv[1]),atoi(argv[2]),atoi(argv[3]));
 return fclose(out)||!ok;
}

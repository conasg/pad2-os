#include <stdio.h>
#include <stdlib.h>
#include "Pad2Gpt.h"
static uint8_t Disk[4*1024*1024];
static size_t Bytes;
static PAD2_GPT_WORK Work;
static unsigned Reads,FailRead;
static int readDisk(void *context,uint64_t lba,size_t n,uint8_t *out) {
  uint32_t b=*(uint32_t *)context;
  if(++Reads==FailRead)return -1;
  if (lba>Bytes/b || n>Bytes-lba*b || n%b) return -1;
  memcpy(out,Disk+lba*b,n);return 0;
}
int main(int argc,char **argv) {
  if (argc!=4)return 2;
  FILE *f=fopen(argv[1],"rb"); if (!f)return 3;
  Bytes=fread(Disk,1,sizeof(Disk),f);fclose(f);
  uint32_t block=(uint32_t)strtoul(argv[2],NULL,10);
  PAD2_GPT_IO io={&block,block,Bytes/block-1,readDisk};PAD2_GPT g;
  int valid=Pad2GptRead(&io,&Work,&g);
  if (valid!=atoi(argv[3]))return 4;
  unsigned failure=99;
  if(Pad2GptReadDetailed(&io,&Work,&g,&failure)!=valid || (failure==0)!=valid)return 7;
  if (valid) {
    const unsigned expected[4]={2,3,7,8};
    for(FailRead=1;FailRead<=4;++FailRead) {
      Reads=0;
      if(Pad2GptReadDetailed(&io,&Work,&g,&failure) || failure!=expected[FailRead-1])return 8;
    }
    FailRead=0;
    if(!Pad2GptRead(&io,&Work,&g))return 9;
    const uint8_t *e=g.Entries; uint8_t hd[42]={4,1,42,0,1};
    memcpy(hd+8,e+32,8);uint64_t count=Pad2Gpt64(e+40)-Pad2Gpt64(e+32)+1;
    for (unsigned i=0;i<8;++i)hd[16+i]=(uint8_t)(count>>(8*i));
    memcpy(hd+24,e+16,16);hd[40]=hd[41]=2;
    if (Pad2GptEsp(&g,g.DiskGuid,e+16)!=0 || !Pad2GptHardDrive(&g,0,hd,42))return 5;
    for (size_t i=0;i<42;++i) {hd[i]^=1;if(Pad2GptHardDrive(&g,0,hd,42))return 6;hd[i]^=1;}
  }
  return 0;
}

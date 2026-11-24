#include <stdio.h>
#include "Pad2Gpt.h"
static uint8_t Primary[24576],Backup[20480];
static PAD2_GPT_WORK Work;
static uint64_t Last;
static int readSaved(void *c,uint64_t lba,size_t n,uint8_t *out){
  (void)c;
  if(lba<6 && n<=sizeof(Primary)-lba*4096){memcpy(out,Primary+lba*4096,n);return 0;}
  if(lba>=Last-4 && lba<=Last && n<=(Last-lba+1)*4096){memcpy(out,Backup+(lba-(Last-4))*4096,n);return 0;}
  return -1;
}
int main(int argc,char **argv){
  if(argc!=3)return 2;
  FILE *f=fopen(argv[1],"rb");if(!f)return 3;size_t n=fread(Primary,1,sizeof(Primary),f);fclose(f);if(n!=sizeof(Primary))return 4;
  f=fopen(argv[2],"rb");if(!f)return 3;n=fread(Backup,1,sizeof(Backup),f);fclose(f);if(n!=sizeof(Backup))return 4;
  Last=Pad2Gpt64(Primary+4096+32);PAD2_GPT_IO io={NULL,4096,Last,readSaved};PAD2_GPT g;
  if(!Pad2GptRead(&io,&Work,&g)){puts("FAIL: saved GPT rejected");return 5;}
  unsigned used=0,esp=0;
  for(unsigned i=0;i<g.Count;++i){const uint8_t *e=g.Entries+i*g.EntryBytes;
    if(!Pad2BsZero(e,16))++used;if(Pad2GptEsp(&g,g.DiskGuid,e+16)==(int)i)++esp;}
  printf("PASS: saved GPT mirrors validate; %u partitions, %u ESPs, last LBA %llu\n",used,esp,(unsigned long long)Last);
  return 0;
}

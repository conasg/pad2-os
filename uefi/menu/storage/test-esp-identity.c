#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "Pad2EspIdentity.h"
static uint8_t Disk[4*1024*1024];static size_t Bytes;static PAD2_GPT_WORK Work;
static int read_disk(void *ctx,uint64_t lba,size_t n,uint8_t *out){uint32_t block=*(uint32_t*)ctx;if(lba>Bytes/block||n>Bytes-lba*block||n%block)return -1;memcpy(out,Disk+lba*block,n);return 0;}
int main(int argc,char **argv){
 assert(argc==3);FILE*f=fopen(argv[1],"rb");assert(f);Bytes=fread(Disk,1,sizeof(Disk),f);assert(!ferror(f)&&feof(f));fclose(f);
 uint32_t block=(uint32_t)strtoul(argv[2],NULL,10);assert(Bytes&&Bytes%block==0);
 PAD2_GPT_IO io={&block,block,Bytes/block-1,read_disk};PAD2_GPT g;assert(Pad2GptRead(&io,&Work,&g));
 PAD2_ESP_IDENTITY e={.BlockBytes=block,.PartitionNumber=1,.DiskLastBlock=io.LastBlock,.FirstBlock=64,.BlockCount=256};
 memcpy(e.DiskGuid,g.DiskGuid,16);memcpy(e.PartitionGuid,g.Entries+16,16);unsigned cases=0;
 assert(Pad2EspMatchIdentity(&io,&g,&e)==Pad2EspIdentityOk);cases++;
 PAD2_ESP_IDENTITY bad;
 for(unsigned i=0;i<16;i++){bad=e;bad.DiskGuid[i]^=1;assert(Pad2EspMatchIdentity(&io,&g,&bad)==Pad2EspIdentityDisk);cases++;
  bad=e;bad.PartitionGuid[i]^=1;assert(Pad2EspMatchIdentity(&io,&g,&bad)==Pad2EspIdentityPartition);cases++;}
 bad=e;bad.PartitionNumber=2;assert(Pad2EspMatchIdentity(&io,&g,&bad)==Pad2EspIdentityPartition);cases++;
 bad=e;bad.FirstBlock++;assert(Pad2EspMatchIdentity(&io,&g,&bad)==Pad2EspIdentityGeometry);cases++;
 bad=e;bad.BlockCount++;assert(Pad2EspMatchIdentity(&io,&g,&bad)==Pad2EspIdentityGeometry);cases++;
 bad=e;bad.DiskLastBlock--;assert(Pad2EspMatchIdentity(&io,&g,&bad)==Pad2EspIdentityDisk);cases++;
 bad=e;bad.BlockBytes=block==512?4096:512;assert(Pad2EspMatchIdentity(&io,&g,&bad)==Pad2EspIdentityDisk);cases++;
 uint8_t type=g.Entries[0];Work.Table[0]^=1;assert(Pad2EspMatchIdentity(&io,&g,&e)==Pad2EspIdentityPartition);Work.Table[0]=type;cases++;
 uint64_t scale=block/512;
 assert(Pad2EspMatchLinux512(&e,64*scale,256*scale)==Pad2EspIdentityOk);cases++;
 assert(Pad2EspMatchLinux512(&e,64*scale+1,256*scale)==Pad2EspIdentityLinuxGeometry);cases++;
 assert(Pad2EspMatchLinux512(&e,64*scale,256*scale+1)==Pad2EspIdentityLinuxGeometry);cases++;
 if(block==4096){assert(Pad2EspMatchLinux512(&e,64,256)==Pad2EspIdentityLinuxGeometry);cases++;}
 bad=e;bad.FirstBlock=UINT64_MAX;bad.BlockCount=2;assert(Pad2EspMatchIdentity(&io,&g,&bad)==Pad2EspIdentityInvalid);cases++;
 bad=e;bad.BlockCount=0;assert(Pad2EspMatchIdentity(&io,&g,&bad)==Pad2EspIdentityInvalid);cases++;
 bad=e;bad.PartitionNumber=0;assert(Pad2EspMatchIdentity(&io,&g,&bad)==Pad2EspIdentityInvalid);cases++;
 bad=e;memset(bad.PartitionGuid,0,16);assert(Pad2EspMatchIdentity(&io,&g,&bad)==Pad2EspIdentityInvalid);cases++;
 bad=e;bad.BlockBytes=1025;assert(Pad2EspMatchLinux512(&bad,64,256)==Pad2EspIdentityInvalid);cases++;
 bad=e;bad.BlockBytes=4096;bad.FirstBlock=UINT64_MAX/8+1;assert(Pad2EspMatchLinux512(&bad,0,2048)==Pad2EspIdentityInvalid);cases++;
 assert(Pad2EspMatchIdentity(NULL,&g,&e)==Pad2EspIdentityInvalid);cases++;
 assert(Pad2EspMatchLinux512(NULL,0,0)==Pad2EspIdentityInvalid);cases++;
 printf("PASS: %u ESP identity/geometry cases at %u-byte blocks\n",cases,block);
}

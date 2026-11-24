#include "Pad2SpmiOwnership.h"
#include <assert.h>
#include <stdio.h>
static uint16_t heads[256],owners[4]={0,1,2,3};
static uint8_t records[6*4];
static PAD2_SPMI_MAP map={heads,256,records,sizeof(records),owners,4,4,0};
static void setup(unsigned peripheral){
 for(unsigned i=0;i<256;++i)heads[i]=0x400;
 memset(records,0,sizeof(records));heads[peripheral]=0;
 records[0]=3;records[1]=0x20;records[4]=0;records[5]=4;
 map=(PAD2_SPMI_MAP){heads,256,records,sizeof(records),owners,4,4,0};
}
static void expect(int status,unsigned peripheral){
 PAD2_SPMI_OWNERSHIP out={99,99,99};
 assert(Pad2SpmiOwnership(&map,3,(uint8_t)peripheral,&out)==status);
 if(status!=Pad2MapOk)assert(!out.WriteChannel&&!out.IrqChannel&&!out.Visited);
}
int main(void){unsigned cases=0;
 for(unsigned p=0;p<256;++p){
  setup(p);expect(Pad2MapOk,p);++cases;
  /* A legal writer can have its IRQ delivered to another EE. */
  records[1]=0;records[4]=1;records[5]=0;
  records[6]=3;records[7]=0x21;records[10]=0;records[11]=4;
  expect(Pad2MapDenied,p);++cases;
  records[7]=1;expect(Pad2MapMissing,p);++cases;
  PAD2_SPMI_OWNERSHIP readOnly;
  assert(Pad2SpmiResolve(&map,3,(uint8_t)p,&readOnly,0)==Pad2MapOk);
  assert(readOnly.WriteChannel==0);++cases;
  records[7]=0x20;expect(Pad2MapDenied,p);++cases;
 }
 setup(0x13);records[5]=0;expect(Pad2MapInvalid,0x13);++cases; /* self cycle */
 setup(0x13);records[4]=1;records[5]=0;records[6]=3;records[7]=1;
 expect(Pad2MapInvalid,0x13);++cases; /* two-node cycle */
 setup(0x13);records[4]=4;records[5]=0;expect(Pad2MapInvalid,0x13);++cases;
 setup(0x13);heads[0x13]=0x800;expect(Pad2MapInvalid,0x13);++cases;
 setup(0x13);records[5]=8;expect(Pad2MapInvalid,0x13);++cases;
 setup(0x13);records[0]=16;expect(Pad2MapInvalid,0x13);++cases;
 setup(0x13);records[1]=0x24;expect(Pad2MapInvalid,0x13);++cases;
 setup(0x13);map.CurrentOwner=4;expect(Pad2MapInvalid,0x13);++cases;
 setup(0x13);map.RecordBytes--;expect(Pad2MapInvalid,0x13);++cases;
 setup(0x13);map.ChannelCount=1025;expect(Pad2MapInvalid,0x13);++cases;
 setup(0x13);map.HeadCount=255;expect(Pad2MapInvalid,0x13);++cases;
 setup(0x13);map.Owners=NULL;expect(Pad2MapInvalid,0x13);++cases;
 setup(0x13);expect(Pad2MapMissing,0x14);++cases;
 setup(0x13);records[0]=2;expect(Pad2MapMissing,0x13);++cases;
 setup(0x13);records[1]=1;PAD2_SPMI_OWNERSHIP foreignRead;
 assert(Pad2SpmiResolve(&map,3,0x13,&foreignRead,0)==Pad2MapOk);
 assert(foreignRead.WriteChannel==0);expect(Pad2MapMissing,0x13);++cases;
 assert(Pad2SpmiOwnership(NULL,3,0x13,NULL)==Pad2MapInvalid);++cases;
 /* Exercise the maximum accepted chain, including a terminal cycle. */
 uint8_t large[6*PAD2_SPMI_CHANNEL_LIMIT]={0};
 for(unsigned i=0;i<PAD2_SPMI_CHANNEL_LIMIT;++i){
  large[i*6]=2;large[i*6+1]=1;
  unsigned next=i+1;
  large[i*6+4]=(uint8_t)next;large[i*6+5]=(uint8_t)(next>>8);
 }
 setup(0x13);map.Records=large;map.RecordBytes=sizeof(large);
 map.ChannelCount=PAD2_SPMI_CHANNEL_LIMIT;
 large[6*(PAD2_SPMI_CHANNEL_LIMIT-1)]=3;
 large[6*(PAD2_SPMI_CHANNEL_LIMIT-1)+1]=0x20;
 PAD2_SPMI_OWNERSHIP full;
 assert(Pad2SpmiOwnership(&map,3,0x13,&full)==Pad2MapOk);
 assert(full.Visited==PAD2_SPMI_CHANNEL_LIMIT&&full.WriteChannel==1023&&full.IrqChannel==1023);++cases;
 large[6*(PAD2_SPMI_CHANNEL_LIMIT-1)+4]=0;
 large[6*(PAD2_SPMI_CHANNEL_LIMIT-1)+5]=0;
 expect(Pad2MapInvalid,0x13);++cases;
 printf("PASS: %u bounded ownership/alias/cycle/bounds cases; no device IO\n",cases);
}

#include "Pad2ShutdownIrqBinding.h"
#include <assert.h>
#include <stdio.h>
typedef struct {
 PAD2_IRQ_SNAPSHOT Snapshot;
 unsigned Snapshots,Reads,Writes,FailSnapshot,ChangeSnapshot,FailRead,ShortRead,FailWrite;
 uint8_t Enabled,Latched;
} TEST;
static uint64_t snapshot(void *context,PAD2_IRQ_SNAPSHOT *out){
 TEST *t=context;++t->Snapshots;
 if(t->Snapshots==t->FailSnapshot)return PAD2_IRQ_DEVICE;
 *out=t->Snapshot;
 if(t->Snapshots==t->ChangeSnapshot)out->Buses[0].Records[0]^=1;
 return 0;
}
static uint64_t read_byte(void *context,PAD2_IRQ_TARGET target,uint16_t address,
 uint8_t *value,uint32_t *bytes){
 TEST *t=context;++t->Reads;
 assert(target.Bus==0&&target.Slave==0&&target.Peripheral==0x1300);
 if(t->Reads==t->FailRead)return PAD2_IRQ_DEVICE;
 assert(address==0x1315||address==0x1318);
 *value=address==0x1315?t->Enabled:t->Latched;
 *bytes=t->Reads==t->ShortRead?0:1;return 0;
}
static uint64_t write_byte(void *context,PAD2_IRQ_TARGET target,uint16_t address,uint8_t value){
 TEST *t=context;++t->Writes;
 assert(target.Bus==0&&target.Slave==0&&target.Peripheral==0x1300);
 assert(address==0x1316||address==0x1314);
 if(t->Writes==t->FailWrite)return PAD2_IRQ_DEVICE;
 if(address==0x1316){assert(value==t->Enabled);t->Enabled&=(uint8_t)~value;}
 else{assert(value==t->Latched);t->Latched&=(uint8_t)~value;}
 return 0;
}
static void setup(TEST *t){
 memset(t,0,sizeof(*t));
 for(unsigned bus=0;bus<2;++bus){
  PAD2_IRQ_BUS_SNAPSHOT *x=&t->Snapshot.Buses[bus];
  x->ChannelCount=bus?128:896;
  for(unsigned i=0;i<256;++i)x->Heads[i]=0x400;
  for(unsigned i=0;i<8;++i)x->Owners[i]=(uint16_t)(1U<<i);
 }
 PAD2_IRQ_BUS_SNAPSHOT *x=&t->Snapshot.Buses[0];
 x->Heads[0x13]=0;x->Records[1]=0x20;x->Records[5]=4;
 t->Enabled=3;t->Latched=8;
}
static uint64_t prepare(TEST *t,PAD2_IRQ_BINDING *b){
 PAD2_IRQ_PLATFORM o={t,snapshot,read_byte,write_byte};
 PAD2_IRQ_TARGET target={0,0,0x1300};
 return Pad2BindingPrepare(b,&o,&target,1);
}
int main(void){unsigned cases=0;TEST t;PAD2_IRQ_BINDING b;
 for(unsigned mask=0;mask<256;++mask){
  setup(&t);t.Enabled=(uint8_t)mask;t.Latched=(uint8_t)(255-mask);
  assert(!prepare(&t,&b)&&!t.Writes);
  assert(!Pad2BindingExecute(&b,1,1,1)&&b.Plan.Completed&&!b.ExecuteAllowed);
  assert(!t.Enabled&&!t.Latched&&b.Writes==t.Writes&&b.Reads==t.Reads);
  unsigned writes=t.Writes;
  assert(Pad2BindingExecute(&b,1,1,1)==PAD2_IRQ_DENIED&&t.Writes==writes);++cases;
 }
 /* Refuse every snapshot fault/change point reached in the successful path. */
 setup(&t);assert(!prepare(&t,&b));assert(!Pad2BindingExecute(&b,1,1,1));
 unsigned snapshots=t.Snapshots;
 for(unsigned kind=0;kind<2;++kind)for(unsigned at=1;at<=snapshots;++at){
  setup(&t);if(kind)t.ChangeSnapshot=at;else t.FailSnapshot=at;
  uint64_t s=prepare(&t,&b);if(!s)s=Pad2BindingExecute(&b,1,1,1);
  assert(s&&!b.Plan.Completed&&t.Writes<=2&&!b.ExecuteAllowed);
  assert(b.Failure==(kind?(at==1?Pad2BindingOwnership:Pad2BindingChanged):Pad2BindingPlatform));
  if(t.Writes)assert(b.Plan.NeedsReset);
  ++cases;
 }
 for(unsigned mode=0;mode<5;++mode){
  setup(&t);
  if(mode==0)t.Snapshot.Buses[0].Records[1]=0; /* no IRQ delivery */
  if(mode==1){ /* writer owned, IRQ delivered to another EE */
   PAD2_IRQ_BUS_SNAPSHOT *x=&t.Snapshot.Buses[0];
   x->Records[1]=0;x->Records[4]=1;x->Records[5]=0;
   x->Records[7]=0x21;x->Records[11]=4;
  }
  if(mode==2)t.Snapshot.Buses[0].Records[5]=0; /* cycle */
  if(mode==3)t.Snapshot.Buses[0].CurrentOwner=1;
  if(mode==4)t.Snapshot.Buses[1].ChannelCount=129;
  assert(prepare(&t,&b)&&!t.Reads&&!t.Writes);++cases;
 }
 for(unsigned kind=0;kind<3;++kind)for(unsigned at=1;at<=8;++at){
  setup(&t);if(kind==0)t.FailRead=at;else if(kind==1)t.ShortRead=at;else t.FailWrite=at;
  uint64_t s=prepare(&t,&b);if(!s)s=Pad2BindingExecute(&b,1,1,1);
  if(s)assert(!b.Plan.Completed);
  assert(t.Writes<=2&&!b.ExecuteAllowed);++cases;
 }
 for(unsigned missing=0;missing<3;++missing){
  setup(&t);assert(!prepare(&t,&b));
  assert(Pad2BindingExecute(&b,missing!=0,missing!=1,missing!=2)&&!t.Writes);++cases;
 }
 setup(&t);assert(!prepare(&t,&b));
 PAD2_IRQ_TARGET target={0,0,0x1300};
 assert(Pad2BindingWrite(&b,target,0x1316,1)&&!t.Writes);++cases;
 assert(Pad2BindingWrite(&b,target,0x1352,1)&&!t.Writes);++cases;
 printf("PASS: %u composed ownership/snapshot/peripheral-cleanup cases under sanitizers\n",cases);
}

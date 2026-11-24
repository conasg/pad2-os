#include <assert.h>
#include <stdio.h>
#include "Pad2ShutdownIrqPolicy.h"
typedef struct {
 uint8_t Enabled[72],Latched[72];unsigned Reads,Writes,Validations;
 unsigned ReadFail,ShortRead,WriteFail,ValidateFail,IgnoreWrite,ChangeRead,LateLatch;
} TEST;
static unsigned index_of(PAD2_IRQ_TARGET t){
 for(unsigned i=0;i<72;++i){PAD2_IRQ_TARGET a=Pad2NativeIrqTargets[i];
  if(t.Bus==a.Bus&&t.Slave==a.Slave&&t.Peripheral==a.Peripheral)return i;
 }
 assert(0);return 0;
}
static uint64_t validate(void *p){TEST*t=p;return ++t->Validations==t->ValidateFail?PAD2_IRQ_DENIED:0;}
static uint64_t read_byte(void *p,PAD2_IRQ_TARGET target,uint16_t address,uint8_t *value,uint32_t *bytes){
 TEST*t=p;unsigned i=index_of(target);++t->Reads;
 assert(address==target.Peripheral+0x15||address==target.Peripheral+0x18);
 if(t->Reads==t->ReadFail)return PAD2_IRQ_DEVICE;
 *bytes=t->Reads==t->ShortRead?0:1;
 *value=address==target.Peripheral+0x15?t->Enabled[i]:t->Latched[i];
 if(t->Reads==t->ChangeRead)*value^=0x80;
 if(t->LateLatch&&t->Writes&&address==target.Peripheral+0x18)*value^=0x40;
 return 0;
}
static uint64_t write_byte(void *p,PAD2_IRQ_TARGET target,uint16_t address,uint8_t value){
 TEST*t=p;unsigned i=index_of(target);++t->Writes;assert(value);
 assert(address==target.Peripheral+0x16||address==target.Peripheral+0x14);
 if(t->Writes==t->WriteFail)return PAD2_IRQ_DEVICE;
 if(!t->IgnoreWrite){
  if(address==target.Peripheral+0x16){assert(value==t->Enabled[i]);t->Enabled[i]&=(uint8_t)~value;}
  else{assert(value==t->Latched[i]);t->Latched[i]&=(uint8_t)~value;}
 }
 return 0;
}
static PAD2_IRQ_IO io(TEST*t){return (PAD2_IRQ_IO){t,validate,read_byte,write_byte};}
int main(void){
 unsigned cases=0;
 for(unsigned mask=0;mask<256;++mask){
  TEST t={0};t.Enabled[0]=(uint8_t)mask;t.Latched[0]=(uint8_t)(255-mask);
  PAD2_IRQ_IO o=io(&t);PAD2_IRQ_PLAN p;
  assert(!Pad2IrqPrepare(&o,Pad2NativeIrqTargets,1,&p)&&!t.Writes);
  assert(!Pad2IrqExecute(&o,&p,1,1,1,1)&&p.Completed);
  assert(!t.Enabled[0]&&!t.Latched[0]&&t.Writes==(unsigned)(mask!=0)+(unsigned)(mask!=255));
  unsigned writes=t.Writes;assert(Pad2IrqExecute(&o,&p,1,1,1,1)==PAD2_IRQ_DENIED&&t.Writes==writes);++cases;
 }
 for(unsigned kind=0;kind<7;++kind){
  for(unsigned at=1;at<=9;++at){
   TEST t={0};t.Enabled[0]=3;t.Latched[0]=8;PAD2_IRQ_IO o=io(&t);PAD2_IRQ_PLAN p;
   if(kind==0)t.ReadFail=at;else if(kind==1)t.ShortRead=at;
   else if(kind==2)t.ChangeRead=at;else if(kind==3)t.ValidateFail=at;
   else if(kind==4)t.WriteFail=at;else if(kind==5)t.IgnoreWrite=1;else t.LateLatch=1;
   uint64_t s=Pad2IrqPrepare(&o,Pad2NativeIrqTargets,1,&p);
   if(!s)s=Pad2IrqExecute(&o,&p,1,1,1,1);
   assert(t.Writes<=2&&p.Writes==t.Writes);
   if(s)assert(!p.Completed);
   if(t.Writes)assert(p.NeedsReset);
   if(t.ReadFail&&t.ReadFail<=4)assert(!t.Writes);
   if(t.ShortRead&&t.ShortRead<=4)assert(!t.Writes);
   ++cases;
  }
 }
 for(unsigned bad=0;bad<4;++bad){
  TEST t={0};PAD2_IRQ_IO o=io(&t);PAD2_IRQ_PLAN p;assert(!Pad2IrqPrepare(&o,Pad2NativeIrqTargets,1,&p));
  assert(Pad2IrqExecute(&o,&p,bad!=0,bad!=1,bad!=2,bad!=3)==PAD2_IRQ_DENIED&&!t.Writes);++cases;
 }
 TEST t={0};PAD2_IRQ_IO o=io(&t);PAD2_IRQ_PLAN p;
 PAD2_IRQ_TARGET bad[]={{0,0,0x800},{0,0,0x7f5e},{0,15,0x1300}};
 for(unsigned i=0;i<3;++i){assert(Pad2IrqPrepare(&o,bad+i,1,&p)==PAD2_IRQ_DENIED);++cases;}
 PAD2_IRQ_TARGET duplicate[]={Pad2NativeIrqTargets[0],Pad2NativeIrqTargets[0]};
 assert(Pad2IrqPrepare(&o,duplicate,2,&p)==PAD2_IRQ_DATA);++cases;
 assert(Pad2IrqPrepare(&o,Pad2NativeIrqTargets,73,&p)==PAD2_IRQ_DATA);++cases;
 assert(!Pad2IrqPrepare(&o,Pad2NativeIrqTargets,72,&p)&&!t.Writes);
 assert(!Pad2IrqExecute(&o,&p,1,1,1,1)&&!t.Writes&&p.Completed);++cases;
 assert(!Pad2IrqPrepare(&o,Pad2NativeIrqTargets,1,&p));p.Rows[0].Target=bad[0];
 assert(Pad2IrqExecute(&o,&p,1,1,1,1)==PAD2_IRQ_DENIED&&!t.Writes);++cases;
 assert(Pad2IrqPrepare(NULL,Pad2NativeIrqTargets,1,&p)==PAD2_IRQ_DATA);++cases;
 assert(Pad2IrqExecute(NULL,&p,1,1,1,1)!=0);++cases;
 printf("PASS: %u scoped IRQ policy/readback/failure/one-shot cases under sanitizers\n",cases);
}

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "Pad2TlmmSnapshot.h"
typedef struct {
 unsigned Reads,Generations,FailRead,FailGeneration,ChangeGeneration,ZeroGeneration;
 unsigned ChangeIndex,ChangeControlBit,ChangeIoBit,Mutate,LiveInput;
} MODEL;
static uint64_t generation(void *ctx,uint64_t *out){
 MODEL *m=ctx;m->Generations++;
 if(m->Generations==m->FailGeneration)return UINT64_C(0x8000000000000007);
 *out=m->ZeroGeneration?0:42+(m->Generations==m->ChangeGeneration);
 return 0;
}
static uint64_t readpin(void *ctx,uint32_t pin,uint32_t *control,uint32_t *io){
 MODEL *m=ctx;unsigned index=m->Reads%6,pass=m->Reads/6;
 assert(m->Reads<12&&pin==Pad2TlmmTouchPin(index));m->Reads++;
 *control=UINT32_C(0xa5001848)+index;*io=UINT32_C(0x40000002);
 if(m->LiveInput&&pass)*io^=1;
 if(m->Mutate&&pass&&index==m->ChangeIndex){
  if(m->ChangeControlBit<32)*control^=UINT32_C(1)<<m->ChangeControlBit;
  if(m->ChangeIoBit<32)*io^=UINT32_C(1)<<m->ChangeIoBit;
 }
 /* Deliberately fill outputs even on error; collector must ignore them. */
 return m->Reads==m->FailRead?UINT64_C(0x8000000000000021):0;
}
static unsigned Cases;
static PAD2_TLMM_SNAPSHOT_RESULT check(MODEL *m,PAD2_TLMM_SNAPSHOT_RESULT expected){
 PAD2_TLMM_SNAPSHOT s;memset(&s,0xa5,sizeof(s));PAD2_TLMM_SNAPSHOT_DIAG d;
 PAD2_TLMM_SNAPSHOT_READER r={m,readpin,generation};
 PAD2_TLMM_SNAPSHOT_RESULT result=Pad2TlmmCapture(&r,&s,&d);assert(result==expected);
 if(result==Pad2TlmmSnapshotOk){
  assert(s.Valid&&s.Generation==42&&m->Reads==12&&m->Generations==3&&d.Pass==3);
  for(unsigned i=0;i<6;i++){
   assert(s.Pins[i].Pin==Pad2TlmmTouchPin(i));
   assert(s.Pins[i].Control==UINT32_C(0xa5001848)+i);
   assert(s.Pins[i].IoFirst==UINT32_C(0x40000002));
   assert(s.Pins[i].IoLast==(UINT32_C(0x40000002)^m->LiveInput));
  }
 }else{
  assert(!s.Valid&&!s.Generation);
  for(unsigned i=0;i<6;i++)assert(!s.Pins[i].Pin&&!s.Pins[i].Control&&!s.Pins[i].IoFirst&&!s.Pins[i].IoLast);
  assert(m->Reads<=12&&m->Generations<=3);
  if(m->FailRead){assert(d.Pin==Pad2TlmmTouchPin((m->FailRead-1)%6));assert(d.Pass==1+(m->FailRead-1)/6);assert(d.ReaderStatus==UINT64_C(0x8000000000000021));}
 }
 Cases++;return result;
}
int main(void){
 MODEL m={0};check(&m,Pad2TlmmSnapshotOk);
 m=(MODEL){.LiveInput=1};check(&m,Pad2TlmmSnapshotOk);
 for(unsigned fail=1;fail<=12;fail++){m=(MODEL){.FailRead=fail};check(&m,Pad2TlmmSnapshotReadFailed);assert(m.Reads==fail);}
 for(unsigned fail=1;fail<=3;fail++){m=(MODEL){.FailGeneration=fail};check(&m,Pad2TlmmSnapshotReadFailed);assert(m.Generations==fail);}
 for(unsigned change=2;change<=3;change++){m=(MODEL){.ChangeGeneration=change};check(&m,Pad2TlmmSnapshotGenerationChanged);}
 m=(MODEL){.ZeroGeneration=1};check(&m,Pad2TlmmSnapshotNotReady);assert(m.Reads==0);
 /* Every raw control-bit change is unstable, including EGPIO and unknown bits. */
 for(unsigned pin=0;pin<6;pin++)for(unsigned bit=0;bit<32;bit++){
  m=(MODEL){.Mutate=1,.ChangeIndex=pin,.ChangeControlBit=bit,.ChangeIoBit=32};check(&m,Pad2TlmmSnapshotUnstable);
 }
 /* Only live input is exempt; latch/reserved IO changes invalidate capture. */
 for(unsigned pin=0;pin<6;pin++)for(unsigned bit=1;bit<32;bit++){
  m=(MODEL){.Mutate=1,.ChangeIndex=pin,.ChangeControlBit=32,.ChangeIoBit=bit};check(&m,Pad2TlmmSnapshotUnstable);
 }
 PAD2_TLMM_FIELDS f=Pad2TlmmDecode(3u|(10u<<2)|(5u<<6)|(1u<<9)|(1u<<11)|(1u<<12),3);
 assert(f.Pull==3&&f.Mux==10&&f.DriveCode==5&&f.OutputEnabled&&f.EgpioPresent&&f.EgpioEnabled&&f.InputLevel&&f.OutputLatch);Cases++;
 PAD2_TLMM_SNAPSHOT s;PAD2_TLMM_SNAPSHOT_DIAG d;
 assert(Pad2TlmmCapture(NULL,&s,&d)==Pad2TlmmSnapshotInvalid);Cases++;
 PAD2_TLMM_SNAPSHOT_READER r={&m,readpin,generation};
 assert(Pad2TlmmCapture(&r,NULL,&d)==Pad2TlmmSnapshotInvalid);Cases++;
 assert(Pad2TlmmCapture(&r,&s,NULL)==Pad2TlmmSnapshotInvalid);Cases++;
 r.ReadPin=NULL;assert(Pad2TlmmCapture(&r,&s,&d)==Pad2TlmmSnapshotInvalid);Cases++;
 r.ReadPin=readpin;r.ReadGeneration=NULL;assert(Pad2TlmmCapture(&r,&s,&d)==Pad2TlmmSnapshotInvalid);Cases++;
 assert(Pad2TlmmTouchPin(6)==UINT32_MAX);Cases++;
 printf("PASS: %u bounded snapshot, instability, failure and decoding cases\n",Cases);
}

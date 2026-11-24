#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "Pad2GeniPreflight.h"
typedef struct {unsigned Reads,Generations,FailRead,FailGeneration,ChangeGeneration,ZeroGeneration,ChangeIndex,ChangeBit,Mutate;} MODEL;
static unsigned Cases;
#ifdef PAD2_REFERENCE
void reference_decode(uint32_t,uint32_t,uint32_t,uint32_t,uint32_t *);
#endif
static const uint32_t Values[8]={0x300d0000,9,9,0,0,0x102,0x20400000,0x20400000};
static uint64_t generation(void *ctx,uint64_t *g){MODEL*m=ctx;m->Generations++;*g=m->ZeroGeneration?0:99+(m->Generations==m->ChangeGeneration);return m->Generations==m->FailGeneration?7:0;}
static uint64_t readreg(void *ctx,unsigned block,uint32_t off,uint32_t *v){
 MODEL*m=ctx;assert(m->Reads<16);unsigned i=m->Reads%8,pass=m->Reads/8;
 PAD2_GENI_REGISTER r=Pad2GeniRegister(i);assert(r.Block==block&&r.Offset==off);m->Reads++;
 *v=Values[i];if(m->Mutate&&pass&&i==m->ChangeIndex)*v^=UINT32_C(1)<<m->ChangeBit;
 return m->Reads==m->FailRead?21:0;
}
static void capture(MODEL *m,PAD2_GENI_RESULT expected){
 PAD2_GENI_READER r={m,readreg,generation};PAD2_GENI_SNAPSHOT s;PAD2_GENI_DIAG d;memset(&s,0xa5,sizeof(s));
 assert(Pad2GeniCapture(&r,&s,&d)==expected);assert(m->Reads<=16&&m->Generations<=3);
 if(expected==Pad2GeniCaptureOk){assert(s.Valid&&s.Generation==99&&d.Pass==3);assert(memcmp(s.Raw,Values,sizeof(Values))==0);}
 else{assert(!s.Valid&&!s.Generation);for(unsigned i=0;i<8;i++)assert(!s.Raw[i]);}
 if(m->FailRead){assert(m->Reads==m->FailRead&&d.Index==(m->FailRead-1)%8&&d.ReaderStatus==21);}
 Cases++;
}
int main(void){MODEL m={0};capture(&m,Pad2GeniCaptureOk);
 for(unsigned i=1;i<=16;i++){m=(MODEL){.FailRead=i};capture(&m,Pad2GeniCaptureReadFailed);}
 for(unsigned i=1;i<=3;i++){m=(MODEL){.FailGeneration=i};capture(&m,Pad2GeniCaptureReadFailed);}
 for(unsigned i=2;i<=3;i++){m=(MODEL){.ChangeGeneration=i};capture(&m,Pad2GeniCaptureGenerationChanged);}
 m=(MODEL){.ZeroGeneration=1};capture(&m,Pad2GeniCaptureNotReady);assert(!m.Reads);
 for(unsigned i=0;i<8;i++)for(unsigned bit=0;bit<32;bit++){m=(MODEL){.Mutate=1,.ChangeIndex=i,.ChangeBit=bit};capture(&m,Pad2GeniCaptureUnstable);}
 PAD2_GENI_SNAPSHOT s={.Generation=99,.Valid=1};memcpy(s.Raw,Values,sizeof(Values));
 PAD2_GENI_ASSESSMENT a=Pad2GeniAssess(&s);assert(!a.Flags&&a.Major==3&&a.Minor==13&&a.Protocol==1&&a.TxDepth==64&&a.RxDepth==64&&a.TxWidth==32&&a.RxWidth==32);Cases++;
 for(unsigned version=0;version<4;version++){
  s.Raw[0]=(uint32_t[]){0x30090000,0x300a0000,0x40000000,0x2fff0000}[version];a=Pad2GeniAssess(&s);
  assert(a.TxDepth==((version==1||version==2)?64:0));Cases++;
 }
 memcpy(s.Raw,Values,sizeof(Values));s.Raw[4]=1;s.Raw[6]=s.Raw[7]=0;a=Pad2GeniAssess(&s);assert(a.Flags==PAD2_GENI_FIFO_DISABLED);Cases++;
 memcpy(s.Raw,Values,sizeof(Values));s.Raw[3]=1;a=Pad2GeniAssess(&s);assert(a.Flags==PAD2_GENI_BUSY);Cases++;
 s.Raw[3]=0x1000;a=Pad2GeniAssess(&s);assert(a.Flags==PAD2_GENI_BUSY);Cases++;
 s.Raw[3]=0;s.Raw[5]=0;a=Pad2GeniAssess(&s);assert(a.Flags==PAD2_GENI_NOT_SPI);Cases++;
 s.Raw[0]=UINT32_MAX;a=Pad2GeniAssess(&s);assert(a.Flags&PAD2_GENI_UNKNOWN_REVISION);Cases++;
 a=Pad2GeniAssess(NULL);assert(a.Flags&(PAD2_GENI_UNKNOWN_REVISION|PAD2_GENI_UNKNOWN_FIFO));Cases++;
 PAD2_GENI_DIAG d;PAD2_GENI_READER r={&m,readreg,generation};assert(Pad2GeniCapture(NULL,&s,&d)==Pad2GeniCaptureInvalid);Cases++;
 assert(Pad2GeniCapture(&r,NULL,&d)==Pad2GeniCaptureInvalid);Cases++;
 assert(Pad2GeniCapture(&r,&s,NULL)==Pad2GeniCaptureInvalid);Cases++;
 r.Read=NULL;assert(Pad2GeniCapture(&r,&s,&d)==Pad2GeniCaptureInvalid);Cases++;
 r.Read=readreg;r.ReadGeneration=NULL;assert(Pad2GeniCapture(&r,&s,&d)==Pad2GeniCaptureInvalid);Cases++;
 assert(Pad2GeniRegister(8).Block==UINT32_MAX);Cases++;
#ifdef PAD2_REFERENCE
 uint32_t random=UINT32_C(0x51644a99);
 for(unsigned i=0;i<10000;i++){
  uint32_t inputs[4],out[5];
  for(unsigned k=0;k<4;k++){random^=random<<13;random^=random>>17;random^=random<<5;inputs[k]=random;}
  inputs[0]=((2u+i%3u)<<28)|((i%16u)<<16)|(inputs[0]&65535u);
  s.Valid=1;s.Raw[0]=inputs[0];s.Raw[6]=inputs[1];s.Raw[7]=inputs[2];s.Raw[5]=inputs[3];
  reference_decode(inputs[0],inputs[1],inputs[2],inputs[3],out);a=Pad2GeniAssess(&s);
  assert(a.Protocol==out[0]&&a.TxDepth==out[1]&&a.RxDepth==out[2]&&a.TxWidth==out[3]&&a.RxWidth==out[4]);Cases++;
 }
#endif
 printf("PASS: %u GENI observation, fault, capability and version cases\n",Cases);
}

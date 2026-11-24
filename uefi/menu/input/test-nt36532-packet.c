#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "Pad2Nt36532Packet.h"
#include "Pad2TouchPolicy.h"
extern int Pad2NtReference(const uint8_t *,uint16_t *,uint16_t *,uint8_t *);
extern int Pad2NtReferenceChecksum(const uint8_t *);
extern int Pad2NtReferencePenChecksum(const uint8_t *);
static unsigned Cases,Differential,Mutations;
static uint32_t Seed=0x36532;
static uint32_t random32(void){Seed=Seed*1664525u+1013904223u;return Seed;}
static PAD2_NT_CONFIG Config={21200,30000,PAD2_NT_HIGH_RES,1};
static void seal(uint8_t p[121]){
 uint8_t sum=0;for(unsigned i=1;i<65;i++)sum=(uint8_t)(sum+p[i]);p[65]=(uint8_t)(0u-sum);
 sum=0;for(unsigned i=66;i<79;i++)sum=(uint8_t)(sum+p[i]);p[79]=(uint8_t)(0u-sum);
}
static void empty(uint8_t p[121]){
 memset(p,0,121);for(unsigned i=0;i<10;i++)p[1+6*i]=0xff;p[66]=0xff;seal(p);
}
static void contact(uint8_t p[121],unsigned record,unsigned id,unsigned status,unsigned x,unsigned y,unsigned w){
 assert(record<10&&id<32);unsigned at=1+6*record;p[at]=(uint8_t)((id<<3)|status);
 p[at+1]=(uint8_t)(x>>8);p[at+2]=(uint8_t)x;p[at+3]=(uint8_t)(y>>8);p[at+4]=(uint8_t)y;p[at+5]=(uint8_t)w;
}
static PAD2_NT_FRAME check(const uint8_t *p,size_t n,const PAD2_NT_CONFIG *cfg,PAD2_NT_RESULT expected){
 struct{uint64_t before;PAD2_NT_FRAME f;uint64_t after;} out;
 memset(&out,0xa5,sizeof(out));out.before=0x1122334455667788ULL;out.after=0x8877665544332211ULL;
 assert(Pad2NtDecode(p,n,cfg,&out.f)==expected);
 assert(out.before==0x1122334455667788ULL&&out.after==0x8877665544332211ULL);
 if(expected!=Pad2NtOk){const uint8_t *b=(const uint8_t *)&out.f;for(size_t i=0;i<sizeof(out.f);i++)assert(!b[i]);}
 Cases++;return out.f;
}
int main(void){uint8_t p[121],q[121],wire[122];PAD2_NT_FRAME f,g;PAD2_NT_CONFIG cfg;
 empty(p);f=check(p,121,&Config,Pad2NtOk);assert(!f.Count&&!f.Mask);
 memset(p,0,121);p[66]=0xff;seal(p);f=check(p,121,&Config,Pad2NtOk);assert(!f.Count);
 empty(p);contact(p,9,10,1,21199,29999,0);seal(p);f=check(p,121,&Config,Pad2NtOk);
 assert(f.Count==1&&f.Mask==(1u<<9)&&f.Point[9].X==21199&&f.Point[9].Y==29999&&f.Point[9].Width==1);
 contact(p,9,10,2,0,0,255);seal(p);f=check(p,121,&Config,Pad2NtOk);assert(f.Point[9].Width==255&&!f.Point[9].X);
 contact(p,9,10,1,21200,10,1);seal(p);check(p,121,&Config,Pad2NtCoordinates);
 contact(p,9,10,1,10,30000,1);seal(p);check(p,121,&Config,Pad2NtCoordinates);
 for(unsigned id=0;id<32;id++)for(unsigned status=1;status<=2;status++){
  empty(p);contact(p,0,id,status,20,30,1);seal(p);
  check(p,121,&Config,id>=1&&id<=10?Pad2NtOk:Pad2NtContactId);
 }
 for(unsigned status=0;status<8;status++){
  empty(p);contact(p,0,1,status,20,30,1);seal(p);
  PAD2_NT_RESULT r=status==0||status==1||status==2?Pad2NtOk:
   status==3||status==5||status==6?Pad2NtCancel:Pad2NtUnknownStatus;
  f=check(p,121,&Config,r);if(!status)assert(!f.Count);
 }
 empty(p);contact(p,0,1,1,20,30,1);contact(p,1,1,2,22,33,1);seal(p);check(p,121,&Config,Pad2NtDuplicateId);
 contact(p,1,1,0,0,0,0);seal(p);check(p,121,&Config,Pad2NtDuplicateId);
 for(unsigned i=0;i<6;i++)p[i+1]=0x77;check(p,121,&Config,Pad2NtRecovery);
 for(unsigned pattern=0;pattern<64;pattern++){
  for(unsigned i=0;i<6;i++)p[i+1]=(pattern&(1u<<i))?0xfd:0xfe;
  check(p,121,&Config,Pad2NtWatchdog);
 }
 empty(p);contact(p,0,1,1,100,200,5);seal(p);
 for(unsigned at=1;at<=65;at++)for(unsigned bit=0;bit<8;bit++){
  memcpy(q,p,121);q[at]^=(uint8_t)(1u<<bit);assert(Pad2NtReferenceChecksum(q)!=0);check(q,121,&Config,Pad2NtChecksum);Mutations++;
 }
 for(unsigned at=66;at<80;at++)for(unsigned bit=0;bit<8;bit++){
  memcpy(q,p,121);q[at]^=(uint8_t)(1u<<bit);assert(Pad2NtReferencePenChecksum(q)!=0);check(q,121,&Config,Pad2NtPenChecksum);Mutations++;
 }
 for(unsigned format=0;format<256;format++){
  memcpy(q,p,121);q[66]=(uint8_t)format;seal(q);check(q,121,&Config,format==255?Pad2NtOk:format==1||format==0xf0?Pad2NtPenEvent:Pad2NtUnknownPenFormat);
 }
 memset(q,0,121);check(q,121,&Config,Pad2NtUnknownPenFormat);
 memcpy(q,p,121);q[0]^=255;check(q,121,&Config,Pad2NtOk);
 memcpy(q,p,121);for(unsigned i=80;i<121;i++)q[i]=(uint8_t)random32();check(q,121,&Config,Pad2NtOk);
 for(unsigned n=0;n<=123;n++){
  uint8_t *exact=malloc(n?n:1);assert(exact);memset(exact,0,n);
  if(n!=121)check(exact,n,&Config,Pad2NtLength);free(exact);
 }
 check(NULL,121,&Config,Pad2NtArgument);check(p,121,NULL,Pad2NtArgument);assert(Pad2NtDecode(p,121,&Config,NULL)==Pad2NtArgument);Cases++;
 for(unsigned mode=0;mode<5;mode++){
  cfg=Config;if(mode==0)cfg.XCount=0;if(mode==1)cfg.YCount=65537;if(mode==2)cfg.PenEnabled=2;if(mode==3)cfg.Protocol=0;if(mode==4)cfg.YCount=0;
  check(p,121,&cfg,mode==3?Pad2NtProtocol:Pad2NtConfig);
 }
 cfg=Config;cfg.XCount=cfg.YCount=65536;empty(p);contact(p,0,1,1,65535,65535,1);seal(p);check(p,121,&cfg,Pad2NtOk);
 empty(p);wire[0]=0xa5;memcpy(wire+1,p,121);assert(Pad2NtDecodeWire(wire,122,&Config,&f)==Pad2NtOk);assert(!f.Count);Cases++;
 for(unsigned n=0;n<=123;n++)if(n!=122){memset(&f,0xa5,sizeof(f));assert(Pad2NtDecodeWire(wire,n,&Config,&f)==Pad2NtLength);assert(!f.Count&&!f.Mask);Cases++;}
 assert(Pad2NtDecodeWire(NULL,122,&Config,&f)==Pad2NtArgument);Cases++;
 uint8_t info[39]={0};PAD2_NT_INFO fw;info[1]=0x23;info[2]=0xdc;info[13]=0xf1;info[14]=2;info[35]=0x34;info[36]=0x12;
 assert(Pad2NtReadInfo(info,39,&fw)==Pad2NtOk&&fw.Version==0x23&&fw.Product==0x1234&&fw.Protocol==0xf1&&fw.SubVersion==2);Cases++;
 info[2]++;assert(Pad2NtReadInfo(info,39,&fw)==Pad2NtChecksum&&!fw.Product);Cases++;
 info[2]--;info[13]=0;assert(Pad2NtReadInfo(info,39,&fw)==Pad2NtProtocol);Cases++;
 assert(Pad2NtReadInfo(NULL,39,&fw)==Pad2NtArgument);assert(Pad2NtReadInfo(info,39,NULL)==Pad2NtArgument);Cases+=2;
 for(unsigned n=0;n<=40;n++)if(n!=39){assert(Pad2NtReadInfo(info,n,&fw)==Pad2NtLength);Cases++;}
 for(unsigned round=0;round<20000;round++){
  empty(p);unsigned count=random32()%11,ids[10];for(unsigned i=0;i<10;i++)ids[i]=i+1;
  for(unsigned i=9;i;i--){unsigned j=random32()%(i+1),v=ids[i];ids[i]=ids[j];ids[j]=v;}
  for(unsigned i=0;i<count;i++)contact(p,i,ids[i],1+random32()%2,random32()%21200,random32()%30000,random32()%256);
  for(unsigned i=61;i<65;i++)p[i]=(uint8_t)random32();seal(p);
  uint16_t x[10]={0},y[10]={0};uint8_t width[10]={0};assert(Pad2NtReferenceChecksum(p)==0&&Pad2NtReferencePenChecksum(p)==0);
  int mask=Pad2NtReference(p,x,y,width);f=check(p,121,&Config,Pad2NtOk);assert(f.Count==count&&f.Mask==mask);
  for(unsigned i=0;i<10;i++)if(mask&(1<<i))assert(f.Point[i].X==x[i]&&f.Point[i].Y==y[i]&&f.Point[i].Width==width[i]);
  wire[0]=(uint8_t)random32();memcpy(wire+1,p,121);wire[1]=(uint8_t)random32();assert(Pad2NtDecodeWire(wire,122,&Config,&g)==Pad2NtOk);assert(!memcmp(&f,&g,sizeof(f)));Differential++;
 }
 /* An invalid frame while a menu press is pending must cancel it; the next
  * valid no-contact frame must only rearm, not activate the old target. */
 PAD2_TOUCH_STATE state={0};PAD2_TOUCH_SAMPLE sample={0,1,0,2,1};
 Pad2TouchStep(&state,&sample);sample.Time=10;sample.Contacts=1;assert(Pad2TouchStep(&state,&sample).Flags&PAD2_TOUCH_FOCUS);
 empty(p);p[65]^=1;sample.Time=50;sample.Valid=Pad2NtDecode(p,121,&Config,&f)==Pad2NtOk;
 assert(!(Pad2TouchStep(&state,&sample).Flags&PAD2_TOUCH_ACTIVATE));empty(p);assert(Pad2NtDecode(p,121,&Config,&f)==Pad2NtOk);
 sample.Time=60;sample.Valid=1;sample.Contacts=f.Count;assert(!(Pad2TouchStep(&state,&sample).Flags&PAD2_TOUCH_ACTIVATE));Cases++;
 printf("PASS: %u packet/argument/error/integration cases; %u differential frames and raw-wire views; %u protected-bit mutations\n",Cases,Differential,Mutations);
 return 0;
}

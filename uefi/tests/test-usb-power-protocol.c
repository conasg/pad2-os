#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "Pad2UsbPowerProtocol.h"
typedef struct {PAD2_UP_STATE State;unsigned Sends,Polls,Waits,Mode;uint32_t Expected[7];} TEST;
static int ready(void *c){TEST *t=c;return !(t->Mode==5&&t->Polls);}
static uint64_t send(void *c,const void *data,size_t bytes){TEST *t=c;t->Sends++;assert(bytes==(t->State.Opcode==4?28:24));assert(!memcmp(data,t->Expected,bytes));return t->Mode==1?PAD2_UP_DEVICE:0;}
static uint64_t poll(void *c){TEST *t=c;t->Polls++;if(t->Mode==2)return PAD2_UP_DEVICE;
 uint32_t reply[]={0x800a,1,t->State.Opcode,t->State.Property,5000000,0};
 if(t->Mode==3)return 0;
 if(t->Mode==6)reply[3]++;
 if(t->Mode==7)reply[5]=1;
 if(t->State.Opcode==4){reply[3]=0;assert(Pad2UpReceive(&t->State,reply,16));}
 else assert(Pad2UpReceive(&t->State,reply,t->Mode==8?20:24));
 if(t->Mode==9){reply[4]++;assert(Pad2UpReceive(&t->State,reply,24));}
 return 0;
}
static int done(void *c){TEST *t=c;return t->Mode!=4;}
static void wait_tick(void *c){((TEST *)c)->Waits++;}
int main(void){unsigned count=0;
 for(unsigned variant=1;variant<=2;++variant)for(unsigned cmd=1;cmd<=4;++cmd) {
  unsigned set=cmd>=3;uint32_t prop=cmd==1?1:variant==1?(cmd==2?18:cmd==3?17:24):(cmd==2?13:cmd==3?12:19);
  for(unsigned mode=0;mode<10;++mode) {
   TEST t={0};t.Mode=mode;t.State.WriteAuthorized=1;
   uint32_t op=cmd==1?0x32:variant==1?(set?0x33:0x32):(set?0x300:0x301);
   uint32_t packet[]={0x800a,1,op,0,prop,set};memcpy(t.Expected,packet,24);
   PAD2_UP_IO io={&t,ready,send,poll,done,wait_tick};uint32_t value=0xdead;
   uint64_t s=Pad2UpRequest(&t.State,&io,variant,cmd,set,set,&value);
   assert((s==0)==(mode==0));assert(t.Sends==1&&t.Polls<=100&&t.Waits<=100);
   assert(!t.State.Active&&t.State.Poisoned==(s!=0));assert(value==(s?0xdead:5000000));
   if(s){assert(Pad2UpRequest(&t.State,&io,variant,cmd,set,set,&value)==PAD2_UP_DENIED);assert(t.Sends==1);}
   count++;
  }
 }
 for(unsigned variant=1;variant<=2;++variant)for(unsigned cmd=5;cmd<=8;++cmd)for(unsigned set=0;set<=1;++set) {
  if(((cmd==5||cmd==7)&&set)||(cmd==8&&!set))continue;
  TEST t={0};t.State.WriteAuthorized=1;
  uint32_t prop=cmd==5?0:variant==1?(cmd==6?22:cmd==7?21:64):(cmd==6?17:cmd==7?16:59);
  uint32_t op=cmd==5?4:variant==1?(set?0x33:0x32):(set?0x300:0x301),v=set?(cmd==8?500:0):0;
  uint32_t packet[]={0x800a,cmd==5?2:1,op,0,prop,v,0};memcpy(t.Expected,packet,sizeof(packet));
  PAD2_UP_IO io={&t,ready,send,poll,done,wait_tick};uint32_t result=0;
  assert(!Pad2UpRequest(&t.State,&io,variant,cmd,set,v,&result));assert(t.Sends==1);count++;
 }
 TEST t={0};PAD2_UP_IO io={&t,ready,send,poll,done,wait_tick};uint32_t value=123;
 for(unsigned cmd=0;cmd<7;++cmd)for(unsigned set=0;set<3;++set) {
  if(!set&&(cmd==1||cmd==2||cmd==5||cmd==6))continue;
  if(set==1&&cmd==6)continue;
  assert(Pad2UpRequest(&t.State,&io,Pad2UpLegacy,cmd,set,0,&value));assert(!t.Sends);count++;
 }
 t.State.Active=1;assert(Pad2UpRequest(&t.State,&io,1,1,0,0,&value)==PAD2_UP_DENIED);t.State.Active=0;
 assert(Pad2UpRequest(&t.State,&io,0,1,0,0,&value)==PAD2_UP_INVALID);
 assert(Pad2UpRequest(&t.State,&io,1,1,0,0,NULL)==PAD2_UP_INVALID);
 t.State.Active=1;t.State.Opcode=0x32;t.State.Property=1;
 uint32_t reply[]={0x800a,1,0x32,1,0,0};
 for(size_t n=0;n<12;++n){assert(!Pad2UpReceive(&t.State,reply,n));count++;}
 assert(!Pad2UpReceive(&t.State,NULL,24));reply[0]++;assert(!Pad2UpReceive(&t.State,reply,24));reply[0]--;
 reply[1]++;assert(!Pad2UpReceive(&t.State,reply,24));reply[1]--;reply[2]++;assert(!Pad2UpReceive(&t.State,reply,24));
 t.State.Active=0;t.State.Observe=1;t.State.SourceKnown=0;
 uint32_t notice[]={0x800a,2,7,0x50};assert(Pad2UpReceive(&t.State,notice,16));assert(t.State.SourceKnown&&t.State.SourceRequested);
 notice[3]=0x51;assert(Pad2UpReceive(&t.State,notice,16));assert(t.State.SourceKnown&&!t.State.SourceRequested);
 notice[3]=0x55;assert(!Pad2UpReceive(&t.State,notice,16));assert(!t.State.SourceRequested);
 assert(Pad2UpReceive(&t.State,notice,12));assert(t.State.NotificationFault);count+=4;
 printf("PASS: %u transaction/fault/packet cases; no hardware access\n",count);
}

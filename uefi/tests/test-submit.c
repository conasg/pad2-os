#include <assert.h>
#include <string.h>
#include <stdio.h>
#ifndef PAD2_SUBMIT_TEST_BYTES
#define PAD2_SUBMIT_TEST_BYTES 12
#endif
#if PAD2_SUBMIT_TEST_BYTES==12
#define TEST_SUBMIT Pad2ShutdownSubmit
#else
#define TEST_SUBMIT(IO,D,N,R) Pad2ChannelSubmit(IO,D,N,PAD2_SUBMIT_TEST_BYTES,R)
#endif
#include "Pad2ShutdownSubmit.h"
typedef struct {unsigned Calls,Polls,Waits,ReadyCalls,Refusals,Mode,Completion;} TEST;
static int ready(void *p){TEST*t=p;++t->ReadyCalls;return t->Mode!=1&&!(t->Mode==8&&t->Polls);}
static int clean(void*p){TEST*t=p;return !t->Completion;}
static int pinned(void*p){TEST*t=p;return t->Mode!=10;}
static uint64_t send(void*p,const void*data,size_t bytes,int*n){
 TEST*t=p;assert(data&&bytes==PAD2_SUBMIT_TEST_BYTES);++t->Calls;
 if(t->Mode==2){*n=-11;return PAD2_SUBMIT_DATA;}
 if(t->Mode==3){*n=-5;return PAD2_SUBMIT_DEVICE;}
 if(t->Mode==4){*n=-5;return 0;}
 if(t->Mode==5){*n=0;return PAD2_SUBMIT_DATA;}
 if(t->Mode==6){*n=-5;t->Completion=1;return PAD2_SUBMIT_DATA;}
 if(t->Calls<=t->Refusals){*n=-5;return PAD2_SUBMIT_DATA;}
 *n=0;return 0;
}
static uint64_t poll(void*p){TEST*t=p;++t->Polls;if(t->Mode==7)return PAD2_SUBMIT_DATA;if(t->Mode==9)t->Completion=1;return 0;}
static void wait_tick(void*p){TEST*t=p;++t->Waits;}
int main(void){
 unsigned cases=0;uint32_t packet[PAD2_SUBMIT_TEST_BYTES/4]={0x800a,1,0x47};
 for(unsigned refusals=0;refusals<=101;refusals+=refusals==0?1:refusals==1?49:refusals==50?49:1){
  TEST t={.Refusals=refusals};PAD2_SUBMIT_IO io={&t,ready,clean,pinned,send,poll,wait_tick};PAD2_SUBMIT_RESULT r;
  uint64_t status=TEST_SUBMIT(&io,packet,sizeof(packet),&r);
  assert(t.Calls<=100&&t.Polls<=99&&t.Waits==t.Polls&&r.Attempts==t.Calls&&r.Polls==t.Polls);
  if(refusals<100){assert(!status&&r.Accepted==1&&t.Calls==refusals+1&&t.Polls==refusals);}
  else assert(status==PAD2_SUBMIT_TIMEOUT&&!r.Accepted&&t.Calls==100&&t.Polls==99);
  ++cases;
 }
 for(unsigned mode=1;mode<=10;++mode){
  TEST t={.Mode=mode,.Refusals=100};PAD2_SUBMIT_IO io={&t,ready,clean,pinned,send,poll,wait_tick};PAD2_SUBMIT_RESULT r;
  uint64_t status=TEST_SUBMIT(&io,packet,sizeof(packet),&r);
  assert(status&&!r.Accepted&&t.Calls<2&&t.Polls<2&&!t.Waits);
  if(mode==1)assert(!t.Calls&&status==PAD2_SUBMIT_NOT_READY);
  if(mode>=2&&mode<=6)assert(t.Calls==1&&!t.Polls);
  if(mode==7||mode==8||mode==9)assert(t.Calls==1&&t.Polls==1);
  if(mode==10)assert(t.Calls==1&&!t.Polls&&status==PAD2_SUBMIT_DATA);
  ++cases;
 }
 TEST t={.Completion=1};PAD2_SUBMIT_IO io={&t,ready,clean,pinned,send,poll,wait_tick};PAD2_SUBMIT_RESULT r;
 assert(TEST_SUBMIT(&io,packet,sizeof(packet),&r)==PAD2_SUBMIT_DATA&&!t.Calls);++cases;
 assert(TEST_SUBMIT(NULL,packet,sizeof(packet),&r)==PAD2_SUBMIT_DEVICE&&!r.Accepted);++cases;
 assert(TEST_SUBMIT(&io,packet,sizeof(packet),NULL)==PAD2_SUBMIT_DEVICE);++cases;
 assert(cases==19);
 printf("PASS: %u bounded submission cases for %u-byte packets\n",cases,PAD2_SUBMIT_TEST_BYTES);
}

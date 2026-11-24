#include "Pad2TouchPolicy.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static PAD2_TOUCH_STATE S;static unsigned Cases;
static PAD2_TOUCH_EVENT sample(uint64_t t,unsigned n,int target,uint64_t layout,unsigned valid){PAD2_TOUCH_SAMPLE p={t,layout,n,target,valid};return Pad2TouchStep(&S,&p);}
static void ready(void){memset(&S,0,sizeof(S));assert(!sample(0,0,-1,1,1).Flags);}
static void press(void){assert(sample(10,1,2,1,1).Flags==(PAD2_TOUCH_STOP_COUNTDOWN|PAD2_TOUCH_FOCUS));}
int main(void){
 ready();press();PAD2_TOUCH_EVENT e=sample(50,0,2,1,1);assert(e.Flags==PAD2_TOUCH_ACTIVATE&&e.Target==2);assert(!sample(60,0,2,1,1).Flags);Cases++;
 memset(&S,0,sizeof(S));assert(sample(0,1,2,1,1).Flags==PAD2_TOUCH_STOP_COUNTDOWN);assert(!sample(50,0,2,1,1).Flags);assert(sample(60,1,2,1,1).Flags==(PAD2_TOUCH_STOP_COUNTDOWN|PAD2_TOUCH_FOCUS));assert(sample(100,0,2,1,1).Flags==PAD2_TOUCH_ACTIVATE);Cases++;
 ready();press();assert(!sample(20,0,2,1,1).Flags);Cases++;
 ready();press();assert(!sample(600,0,2,1,1).Flags);assert(sample(650,1,2,1,1).Flags==PAD2_TOUCH_STOP_COUNTDOWN);assert(!sample(660,0,2,1,1).Flags);Cases++;
 ready();press();sample(30,1,3,1,1);assert(!sample(80,0,2,1,1).Flags);Cases++;
 ready();press();sample(30,1,2,2,1);assert(!sample(80,0,2,2,1).Flags);Cases++;
 ready();press();assert(sample(30,2,2,1,1).Flags==PAD2_TOUCH_STOP_COUNTDOWN);assert(!sample(80,0,2,1,1).Flags);Cases++;
 ready();press();assert(!sample(30,0,2,1,0).Flags);assert(!sample(80,0,2,1,1).Flags);Cases++;
 ready();press();assert(!sample(5,0,2,1,1).Flags);Cases++;
 ready();press();Pad2TouchCancel(&S);assert(!sample(80,0,2,1,1).Flags);Cases++;
 ready();assert(sample(10,1,-1,1,1).Flags==PAD2_TOUCH_STOP_COUNTDOWN);assert(sample(50,1,2,1,1).Flags==PAD2_TOUCH_STOP_COUNTDOWN);assert(!sample(80,0,2,1,1).Flags);Cases++;
 ready();press();for(unsigned t=100;t<10500;t+=100)sample(t,1,2,1,1);assert(!sample(10600,0,2,1,1).Flags);Cases++;
 /* Repeat a clean activation after cancellation and after a prior activation. */
 ready();for(unsigned i=0;i<20;i++){uint64_t t=100*i+10;sample(t,1,2,1,1);assert(sample(t+40,0,2,1,1).Flags==PAD2_TOUCH_ACTIVATE);}Cases++;
 ready();press();e=sample(40,0,2,1,1);assert(e.Flags==PAD2_TOUCH_ACTIVATE);Cases++;
 ready();press();sample(510,1,2,1,1);assert(sample(530,0,2,1,1).Flags==PAD2_TOUCH_ACTIVATE);Cases++;
 ready();press();assert(!sample(511,0,2,1,1).Flags);Cases++;
 uint32_t x=99,y=99;
 for(unsigned r=0;r<4;r++)for(unsigned a=0;a<2;a++)for(unsigned b=0;b<2;b++){
  assert(Pad2TouchMap(a?21199:0,b?29999:0,0,21199,0,29999,3000,2120,r,&x,&y));
  unsigned ex=r==0?a:r==1?!b:r==2?!a:b,ey=r==0?b:r==1?a:r==2?!b:!a;
  assert(x==(ex?2999u:0u)&&y==(ey?2119u:0u));Cases++;
 }
 assert(!Pad2TouchMap(21200,0,0,21199,0,29999,3000,2120,0,&x,&y));Cases++;
 assert(!Pad2TouchMap(0,0,1,21199,0,29999,3000,2120,0,&x,&y));Cases++;
 assert(!Pad2TouchMap(0,0,0,UINT64_MAX,0,29999,3000,2120,0,&x,&y));Cases++;
 assert(!Pad2TouchMap(0,0,0,0,0,29999,3000,2120,0,&x,&y));Cases++;
 assert(!Pad2TouchMap(0,0,0,21199,0,29999,3000,2120,4,&x,&y));Cases++;
 assert(Pad2TouchMap(UINT64_MAX-100,UINT64_MAX-50,UINT64_MAX-200,UINT64_MAX,UINT64_MAX-100,UINT64_MAX,3000,2120,0,&x,&y)&&x==1499&&y==1059);Cases++;
 /* Exhaustive coordinate range check for every valid raw axis value. */
 for(unsigned r=0;r<4;r++)for(uint32_t i=0;i<30000;i++){
  assert(Pad2TouchMap(i%21200,i,0,21199,0,29999,3000,2120,r,&x,&y)&&x<3000&&y<2120);}
 Cases+=120000;
 printf("PASS touch policy: %u cases, no hardware; release activation, cancellation, generation and coordinate bounds\n",Cases);
}

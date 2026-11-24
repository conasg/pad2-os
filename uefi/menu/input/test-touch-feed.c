#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "Pad2TouchFeed.h"
static unsigned Hits;
static int32_t hit(void *context,uint32_t x,uint32_t y){assert(context==(void *)1&&x<1000&&y<1000);Hits++;return y<500?42:99;}
static PAD2_NT_CONFIG Config={21200,30000,PAD2_NT_HIGH_RES,1};
static PAD2_NT_FRAME one(unsigned id,unsigned y){PAD2_NT_FRAME f={0};f.Count=1;f.Mask=(uint16_t)(1u<<(id-1));f.Point[id-1].X=10000;f.Point[id-1].Y=(uint16_t)y;f.Point[id-1].Status=1;f.Point[id-1].Width=1;return f;}
static PAD2_TOUCH_EVENT feed(PAD2_TOUCH_FEED *s,unsigned fresh,PAD2_NT_RESULT result,const PAD2_NT_FRAME *f,uint64_t time,uint64_t layout){return Pad2TouchFeed(s,fresh,result,f,&Config,time,layout,1000,1000,0,hit,(void *)1);}
static PAD2_NT_RESULT packet(unsigned kind,PAD2_NT_FRAME *frame){
 uint8_t wire[122]={0},*p=wire+1;for(unsigned i=0;i<10;i++)p[1+6*i]=0xff;p[66]=0xff;
 if(kind){p[1]=(1u<<3)|(kind==4?6:1);p[2]=10000>>8;p[3]=10000&255;p[4]=25000>>8;p[5]=25000&255;p[6]=4;}
 if(kind==5)p[66]=1;
 uint8_t sum=0;for(unsigned i=1;i<65;i++)sum=(uint8_t)(sum+p[i]);p[65]=(uint8_t)(0u-sum);
 sum=0;for(unsigned i=66;i<79;i++)sum=(uint8_t)(sum+p[i]);p[79]=(uint8_t)(0u-sum);
 if(kind==3)p[65]^=1;
 return Pad2NtDecodeWire(wire,122,&Config,frame);
}
int main(void){PAD2_TOUCH_FEED s={0};PAD2_NT_FRAME down=one(1,10000),up={0},other=one(2,10000),multi=down;PAD2_TOUCH_EVENT e;unsigned cases=0;
 /* A release with no coordinates keeps the last target, never screen(0,0). */
 feed(&s,1,Pad2NtOk,&up,0,1);e=feed(&s,1,Pad2NtOk,&down,10,1);assert(e.Flags==(PAD2_TOUCH_STOP_COUNTDOWN|PAD2_TOUCH_FOCUS)&&e.Target==42);
 unsigned before=Hits;e=feed(&s,1,Pad2NtOk,&up,60,1);assert(e.Flags==PAD2_TOUCH_ACTIVATE&&e.Target==42&&Hits==before);cases++;
 memset(&s,0,sizeof(s));PAD2_NT_FRAME low=one(1,25000);feed(&s,1,Pad2NtOk,&up,0,1);e=feed(&s,1,Pad2NtOk,&low,10,1);assert(e.Target==99);
 e=feed(&s,1,Pad2NtOk,&up,60,1);assert(e.Target==99&&(e.Flags&PAD2_TOUCH_ACTIVATE));cases++;
 /* Same row, different finger ID: require a clean release before rearming. */
 memset(&s,0,sizeof(s));feed(&s,1,Pad2NtOk,&up,0,1);feed(&s,1,Pad2NtOk,&down,10,1);e=feed(&s,1,Pad2NtOk,&other,40,1);assert(!(e.Flags&PAD2_TOUCH_ACTIVATE)&&s.Policy.Blocked);
 e=feed(&s,1,Pad2NtOk,&up,60,1);assert(!e.Flags);cases++;
 /* No new input is not a release, even when a stale frame pointer is passed. */
 memset(&s,0,sizeof(s));feed(&s,1,Pad2NtOk,&up,0,1);feed(&s,1,Pad2NtOk,&down,10,1);before=Hits;
 e=feed(&s,0,Pad2NtOk,&up,60,1);assert(!e.Flags&&s.Policy.Pressed&&Hits==before);
 e=feed(&s,1,Pad2NtOk,&up,70,1);assert(e.Flags&PAD2_TOUCH_ACTIVATE);cases++;
 memset(&s,0,sizeof(s));feed(&s,1,Pad2NtOk,&up,0,1);feed(&s,1,Pad2NtOk,&down,10,1);
 e=feed(&s,0,Pad2NtOk,&up,511,1);assert(!e.Flags&&s.Policy.Blocked&&!s.ContactId);assert(!feed(&s,1,Pad2NtOk,&up,520,1).Flags);cases++;
 /* Corruption, recovery and pen/finger cancellation can never release-click. */
 for(unsigned result=Pad2NtArgument;result<=Pad2NtUnknownPenFormat;result++){
  memset(&s,0,sizeof(s));feed(&s,1,Pad2NtOk,&up,0,1);feed(&s,1,Pad2NtOk,&down,10,1);before=Hits;
  e=feed(&s,1,(PAD2_NT_RESULT)result,&down,60,1);assert(!(e.Flags&PAD2_TOUCH_ACTIVATE)&&s.Policy.Blocked&&Hits==before);
  assert(!!(e.Flags&PAD2_TOUCH_STOP_COUNTDOWN)==(result==Pad2NtCancel||result==Pad2NtPenEvent));
  assert(!feed(&s,1,Pad2NtOk,&up,70,1).Flags);cases++;
 }
 multi.Count=2;multi.Mask=3;multi.Point[1]=down.Point[0];
 memset(&s,0,sizeof(s));feed(&s,1,Pad2NtOk,&up,0,1);feed(&s,1,Pad2NtOk,&down,10,1);before=Hits;
 e=feed(&s,1,Pad2NtOk,&multi,40,1);assert(e.Flags==PAD2_TOUCH_STOP_COUNTDOWN&&Hits==before);
 assert(!feed(&s,1,Pad2NtOk,&up,60,1).Flags);cases++;
 for(unsigned mode=0;mode<7;mode++){
  memset(&s,0,sizeof(s));feed(&s,1,Pad2NtOk,&up,0,1);feed(&s,1,Pad2NtOk,&down,10,1);
  PAD2_NT_FRAME f=down;
  if(mode==0){e=feed(&s,1,Pad2NtOk,&up,60,2);assert(!e.Flags);}
  if(mode==1){Pad2TouchFeedCancel(&s);e=feed(&s,1,Pad2NtOk,&up,60,1);assert(!e.Flags);}
  if(mode==2){f.Mask=0x8000;e=feed(&s,1,Pad2NtOk,&f,60,1);assert(!e.Flags);}
  if(mode==3){f.Count=0;e=feed(&s,1,Pad2NtOk,&f,60,1);assert(!e.Flags);}
  if(mode==4){f.Point[0].X=21200;e=feed(&s,1,Pad2NtOk,&f,60,1);assert(!e.Flags);}
  if(mode==5){e=feed(&s,1,Pad2NtOk,NULL,60,1);assert(!e.Flags);}
  if(mode==6){e=feed(&s,1,Pad2NtOk,&down,9,1);assert(!e.Flags);}
  assert(!s.Policy.Pressed&&!s.ContactId);cases++;
 }
 assert(!Pad2TouchFeed(NULL,0,Pad2NtOk,NULL,NULL,0,0,0,0,0,NULL,NULL).Flags);cases++;
 for(unsigned mode=0;mode<9;mode++){
  memset(&s,0,sizeof(s));feed(&s,1,Pad2NtOk,&up,0,1);feed(&s,1,Pad2NtOk,&down,10,1);
  PAD2_NT_CONFIG cfg=Config;unsigned width=1000,rotation=0,ready=1;
  if(mode==0)cfg.XCount=0;if(mode==1)cfg.Protocol=0;if(mode==2)width=0;if(mode==3)rotation=4;
  if(mode==4)cfg.YCount++;if(mode==5)rotation=1;if(mode==6)width=999;if(mode==7)ready=2;
  if(mode==8)cfg.PenEnabled=0;
  e=Pad2TouchFeed(&s,ready,Pad2NtOk,&up,&cfg,60,1,width,1000,rotation,hit,(void *)1);
  assert(!(e.Flags&PAD2_TOUCH_ACTIVATE)&&!s.Policy.Pressed);cases++;
 }
 /* Full raw-wire -> validated frame -> mapped row -> release activation. */
 memset(&s,0,sizeof(s));PAD2_NT_FRAME f;PAD2_NT_RESULT r=packet(0,&f);feed(&s,1,r,&f,0,1);
 r=packet(2,&f);e=feed(&s,1,r,&f,10,1);assert((e.Flags&PAD2_TOUCH_FOCUS)&&e.Target==99);
 r=packet(3,&f);assert(r==Pad2NtChecksum);assert(!(feed(&s,1,r,&f,60,1).Flags&PAD2_TOUCH_ACTIVATE));
 r=packet(0,&f);assert(!feed(&s,1,r,&f,70,1).Flags);
 r=packet(2,&f);assert(feed(&s,1,r,&f,100,1).Target==99);
 r=packet(0,&f);e=feed(&s,1,r,&f,150,1);assert(e.Flags==PAD2_TOUCH_ACTIVATE&&e.Target==99);cases++;
 for(unsigned kind=4;kind<=5;kind++){
  memset(&s,0,sizeof(s));r=packet(0,&f);feed(&s,1,r,&f,0,1);r=packet(2,&f);feed(&s,1,r,&f,10,1);
  r=packet(kind,&f);e=feed(&s,1,r,&f,60,1);assert(e.Flags==PAD2_TOUCH_STOP_COUNTDOWN&&!s.Policy.Pressed);
  r=packet(0,&f);assert(!feed(&s,1,r,&f,70,1).Flags);cases++;
 }
 printf("PASS: %u frame-to-menu identity/release/no-new/error/layout cases\n",cases);
 return 0;
}

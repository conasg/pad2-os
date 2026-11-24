/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Input policy only. No SPI, GPIO, firmware upload, interrupt or UEFI I/O.
 * The adapter supplies validated contact counts and stable menu generations.
 */
#ifndef PAD2_TOUCH_POLICY_H
#define PAD2_TOUCH_POLICY_H
#include <stdint.h>
#include <stddef.h>
#define PAD2_TOUCH_STOP_COUNTDOWN 1u
#define PAD2_TOUCH_FOCUS 2u
#define PAD2_TOUCH_ACTIVATE 4u
#define PAD2_TOUCH_MIN_PRESS_MS 30u
#define PAD2_TOUCH_MAX_GAP_MS 500u
#define PAD2_TOUCH_MAX_PRESS_MS 10000u
typedef struct {
 uint64_t Time,Layout;uint32_t Contacts;int32_t Target;unsigned Valid;
} PAD2_TOUCH_SAMPLE;
typedef struct {
 uint64_t Last,Started,Layout;int32_t Target;unsigned Initialized,Blocked,Pressed;
} PAD2_TOUCH_STATE;
typedef struct {unsigned Flags;int32_t Target;} PAD2_TOUCH_EVENT;
static inline void Pad2TouchCancel(PAD2_TOUCH_STATE *s){
 if(s){s->Pressed=0;s->Blocked=1;s->Target=-1;}
}
static inline PAD2_TOUCH_EVENT Pad2TouchStep(PAD2_TOUCH_STATE *s,const PAD2_TOUCH_SAMPLE *p){
 PAD2_TOUCH_EVENT e={0,-1};
 if(!s||!p)return e;
 if(!s->Initialized){s->Initialized=1;s->Blocked=1;s->Pressed=0;s->Target=-1;s->Last=p->Time;}
 unsigned Broken=p->Time<s->Last || (s->Pressed && p->Time-s->Last>PAD2_TOUCH_MAX_GAP_MS);
 s->Last=p->Time;
 if(Broken || !p->Valid){Pad2TouchCancel(s);return e;}
 if(p->Contacts>1){Pad2TouchCancel(s);e.Flags=PAD2_TOUCH_STOP_COUNTDOWN;return e;}
 if(s->Blocked){if(!p->Contacts)s->Blocked=0;else e.Flags=PAD2_TOUCH_STOP_COUNTDOWN;return e;}
 if(!p->Contacts){
  if(s->Pressed && p->Layout==s->Layout && p->Target==s->Target && s->Target>=0 &&
     p->Time>=s->Started && p->Time-s->Started>=PAD2_TOUCH_MIN_PRESS_MS &&
     p->Time-s->Started<=PAD2_TOUCH_MAX_PRESS_MS){e.Flags=PAD2_TOUCH_ACTIVATE;e.Target=s->Target;}
  s->Pressed=0;s->Target=-1;return e;
 }
 e.Flags=PAD2_TOUCH_STOP_COUNTDOWN;
 if(!s->Pressed){
  if(p->Target<0){s->Blocked=1;return e;}
  s->Pressed=1;s->Started=p->Time;s->Layout=p->Layout;s->Target=p->Target;
  e.Flags|=PAD2_TOUCH_FOCUS;e.Target=p->Target;return e;
 }
 if(p->Layout!=s->Layout || p->Target!=s->Target ||
    p->Time<s->Started || p->Time-s->Started>PAD2_TOUCH_MAX_PRESS_MS)Pad2TouchCancel(s);
 return e;
}
/* Inclusive raw bounds from the input adapter. Do not clamp an invalid sample
 * onto a clickable screen edge. Limit spans to32bits so products fit uint64.
 * Rotation is explicit and must be calibrated on this panel before use. */
static inline int Pad2TouchMap(uint64_t x,uint64_t y,uint64_t xmin,uint64_t xmax,
 uint64_t ymin,uint64_t ymax,uint32_t width,uint32_t height,unsigned rotation,
 uint32_t *outx,uint32_t *outy){
 if(!outx||!outy||!width||!height||width>16384||height>16384||rotation>3||
    xmax<=xmin||ymax<=ymin||xmax-xmin>UINT32_MAX||ymax-ymin>UINT32_MAX||
    x<xmin||x>xmax||y<ymin||y>ymax)return 0;
 uint32_t w=(rotation&1)?height:width,h=(rotation&1)?width:height;
 uint32_t a=(uint32_t)((x-xmin)*(w-1)/(xmax-xmin));
 uint32_t b=(uint32_t)((y-ymin)*(h-1)/(ymax-ymin));
 switch(rotation){
 case 0:*outx=a;*outy=b;break;
 case 1:*outx=width-1-b;*outy=a;break;
 case 2:*outx=width-1-a;*outy=height-1-b;break;
 case 3:*outx=b;*outy=height-1-a;break;
 }
 return 1;
}
#endif

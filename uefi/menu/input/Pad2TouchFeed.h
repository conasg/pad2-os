/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Offline controller-to-menu policy adapter. No bus or EFI input publication.
 */
#ifndef PAD2_TOUCH_FEED_H
#define PAD2_TOUCH_FEED_H
#include "Pad2Nt36532Packet.h"
#include "Pad2TouchPolicy.h"
typedef int32_t (*PAD2_TOUCH_HIT)(void *,uint32_t,uint32_t);
typedef struct {
 PAD2_TOUCH_STATE Policy;
 unsigned ContactId,HavePosition;
 int32_t Target;
 uint32_t X,Y;
 uint32_t XCount,YCount,Width,Height,Rotation,PenEnabled;
} PAD2_TOUCH_FEED;
static inline void Pad2TouchFeedCancel(PAD2_TOUCH_FEED *s){
 if(!s)return;
 Pad2TouchCancel(&s->Policy);s->ContactId=s->HavePosition=0;s->Target=-1;
}
/* HaveNew==0 corresponds to no new input, not to an empty/released frame.
 * Layout and stable targets come from the menu, not from the controller.
 * Raw counts/rotation must have been calibrated before enabling this adapter.
 */
static inline PAD2_TOUCH_EVENT Pad2TouchFeed(PAD2_TOUCH_FEED *s,unsigned HaveNew,
 PAD2_NT_RESULT result,const PAD2_NT_FRAME *frame,const PAD2_NT_CONFIG *cfg,
 uint64_t time,uint64_t layout,uint32_t width,uint32_t height,unsigned rotation,
 PAD2_TOUCH_HIT hit,void *context){
 PAD2_TOUCH_EVENT none={0,-1};if(!s)return none;
 if(!HaveNew){
  if(s->Policy.Pressed&&(time<s->Policy.Last||time-s->Policy.Last>PAD2_TOUCH_MAX_GAP_MS))Pad2TouchFeedCancel(s);
  return none;
 }
 PAD2_TOUCH_SAMPLE sample={time,layout,0,-1,0};
 if(HaveNew!=1)result=Pad2NtArgument;
 if(s->Policy.Pressed&&cfg&&(s->XCount!=cfg->XCount||s->YCount!=cfg->YCount||
    s->Width!=width||s->Height!=height||s->Rotation!=rotation||s->PenEnabled!=cfg->PenEnabled))Pad2TouchFeedCancel(s);
 if(result==Pad2NtCancel||result==Pad2NtPenEvent){
  /* Known non-finger activity pauses default boot and cancels the gesture. */
  sample.Valid=1;sample.Contacts=2;
 }else if(result==Pad2NtOk&&frame&&cfg&&hit&&cfg->Protocol==PAD2_NT_HIGH_RES&&
          cfg->XCount>=2&&cfg->XCount<=65536&&cfg->YCount>=2&&cfg->YCount<=65536&&
          cfg->PenEnabled<=1&&width&&width<=16384&&height&&height<=16384&&rotation<=3){
  unsigned contacts=0;for(unsigned i=0;i<10;++i)if(frame->Mask&(1u<<i))contacts++;
  if(frame->Mask<=0x3ff&&contacts==frame->Count){
   sample.Valid=1;sample.Contacts=contacts;
   if(!contacts)sample.Target=s->HavePosition?s->Target:-1;
   else if(contacts==1){
    unsigned id=1;while(!(frame->Mask&(1u<<(id-1))))id++;
    if(s->ContactId&&id!=s->ContactId)Pad2TouchFeedCancel(s);
    uint32_t x=0,y=0;
    if((frame->Point[id-1].Status!=1&&frame->Point[id-1].Status!=2)||!Pad2TouchMap(frame->Point[id-1].X,frame->Point[id-1].Y,
       0,cfg->XCount-1,0,cfg->YCount-1,width,height,rotation,&x,&y))sample.Valid=0;
    else{
     sample.Target=hit(context,x,y);s->X=x;s->Y=y;
     s->ContactId=id;s->HavePosition=1;s->Target=sample.Target;
    }
   }
  }
 }
 PAD2_TOUCH_EVENT event=Pad2TouchStep(&s->Policy,&sample);
 if(s->Policy.Pressed){s->XCount=cfg->XCount;s->YCount=cfg->YCount;s->Width=width;s->Height=height;s->Rotation=rotation;s->PenEnabled=cfg->PenEnabled;}
 else{s->ContactId=s->HavePosition=0;s->Target=-1;}
 return event;
}
#endif

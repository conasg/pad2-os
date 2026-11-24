/* Offline-only parser for a validated snapshot of the pinned native SPMI map.
 * No pointers into firmware, MMIO, protocol calls or writes are accepted here.
 * Native 3578 prefers the current EE, with a matching-SID fallback for reads;
 * 3a7c reports IRQ ownership separately. Read routes grant no write authority.
 * Platform code must still validate image/memory identity, snapshot stability,
 * bus/APID numbering and TPL before using the result. Not integrated in menu.
 */
#ifndef PAD2_SPMI_OWNERSHIP_H
#define PAD2_SPMI_OWNERSHIP_H
#include "Pad2ShutdownTypes.h"
#define PAD2_SPMI_CHANNEL_LIMIT 1024
typedef struct {
 const uint16_t *Heads; size_t HeadCount;
 const uint8_t *Records; size_t RecordBytes; /* six bytes per channel */
 const uint16_t *Owners; size_t OwnerCount;
 uint16_t ChannelCount, CurrentOwner;
} PAD2_SPMI_MAP;
typedef struct {uint16_t WriteChannel,IrqChannel;unsigned Visited;} PAD2_SPMI_OWNERSHIP;
enum {Pad2MapOk,Pad2MapInvalid,Pad2MapMissing,Pad2MapDenied};
static int Pad2SpmiResolve(const PAD2_SPMI_MAP *m,uint8_t slave,
 uint8_t peripheral,PAD2_SPMI_OWNERSHIP *out,int requireIrq){
 uint8_t seen[PAD2_SPMI_CHANNEL_LIMIT]={0};
 PAD2_SPMI_OWNERSHIP r={0};unsigned haveWrite=0,haveIrq=0,haveSid=0,lastSid=0;
 if(!out)return Pad2MapInvalid;
 memset(out,0,sizeof(*out));
 if(!m||!m->Heads||!m->Records||!m->Owners||slave>15||
    m->HeadCount!=256||!m->ChannelCount||m->ChannelCount>PAD2_SPMI_CHANNEL_LIMIT||
    m->RecordBytes!=(size_t)m->ChannelCount*6||!m->OwnerCount||m->OwnerCount>32||
    m->CurrentOwner>=m->OwnerCount)return Pad2MapInvalid;
 unsigned channel=m->Heads[peripheral];
 if(channel&~0x7ffU)return Pad2MapInvalid;
 if(channel&0x400)return Pad2MapMissing;
 for(unsigned budget=0;budget<m->ChannelCount;++budget){
  if(channel>=m->ChannelCount||seen[channel])return Pad2MapInvalid;
  seen[channel]=1;++r.Visited;
  const uint8_t *p=m->Records+channel*6;
  unsigned sid=p[0]&31,owner=p[1]&31;
  if(sid>15||owner>=m->OwnerCount)return Pad2MapInvalid;
  if(sid==slave){
   ++haveSid;lastSid=channel;
   if(owner==m->CurrentOwner){r.WriteChannel=(uint16_t)channel;++haveWrite;}
   if(p[1]&32){r.IrqChannel=(uint16_t)channel;++haveIrq;}
  }
  unsigned next=(unsigned)p[4]|((unsigned)p[5]<<8);
  if(next&~0x7ffU)return Pad2MapInvalid;
  if(next&0x400){
   /* Native read path 274c -> 27e0 -> 3578 uses the matching-SID fallback
    * if no channel belongs to its preferred EE. It does not call the separate
    * write-owner/IRQ-owner check at 2d3c. This is a route check, not permission
    * to write: cleanup always uses requireIrq=1 below. */
   if(!requireIrq){
    if(!haveSid)return Pad2MapMissing;
    if(haveWrite>1)return Pad2MapDenied;
    if(!haveWrite)r.WriteChannel=(uint16_t)lastSid;
    *out=r;return Pad2MapOk;
   }
   if(!haveWrite)return Pad2MapMissing;
   if(haveWrite!=1)return Pad2MapDenied;
   if(!haveIrq)return Pad2MapMissing;
   unsigned irqOwner=m->Records[(size_t)r.IrqChannel*6+1]&31;
   if(m->Owners[irqOwner]!=m->Owners[m->CurrentOwner])return Pad2MapDenied;
   /* Multiple aliases/IRQ owners are ambiguous for this conservative parser.
    * Do not assume native chain order equals the kernel's highest APID order. */
   if(haveWrite!=1||haveIrq!=1)return Pad2MapDenied;
   *out=r;return Pad2MapOk;
  }
  channel=next;
 }
 return Pad2MapInvalid;
}
static int Pad2SpmiOwnership(const PAD2_SPMI_MAP *m,uint8_t slave,
 uint8_t peripheral,PAD2_SPMI_OWNERSHIP *out){return Pad2SpmiResolve(m,slave,peripheral,out,1);}
#endif

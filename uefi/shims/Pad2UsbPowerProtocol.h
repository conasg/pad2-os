#ifndef PAD2_USB_POWER_PROTOCOL_H
#define PAD2_USB_POWER_PROTOCOL_H
/* Retained oplus_chg_v2.ko: battery_chg_write / battery_chg_callback.
 * One in-flight transaction, no retries after ambiguous delivery. Requests and
 * replies differ: battery ID exists only in the request. No firmware-file writes are
 * possible through this layer; SETs are restricted to AP OTG control, boost,
 * Type-C role and the qualified 500mA current limit.
 * Hardware adapter must establish exact board, source and port-role identity. */
#include <stdint.h>
#include <stddef.h>
#define PAD2_UP_ERROR (UINT64_C(1)<<63)
#define PAD2_UP_INVALID (PAD2_UP_ERROR|2)
#define PAD2_UP_NOT_READY (PAD2_UP_ERROR|6)
#define PAD2_UP_DEVICE (PAD2_UP_ERROR|7)
#define PAD2_UP_DENIED (PAD2_UP_ERROR|15)
#define PAD2_UP_TIMEOUT (PAD2_UP_ERROR|18)
#define PAD2_UP_DATA (PAD2_UP_ERROR|33)
#include "Pad2UsbPowerTypes.h"
/* Emergency off: one boost-off plus at most this many VBUS reads per attempt. Each
 * send after poisoning uses a fresh spare packet, never one the transport may hold. */
#define PAD2_UP_OFF_READS 8
#define PAD2_UP_SPARES 32
#define PAD2_UP_OFF_LOW_UV 800000u
#define PAD2_UP_OFF_GAP_TICKS 5 /* idle Poll()+Wait() cycles before each read (10 ms each) */
typedef struct {
 volatile unsigned Active,Reply,Rejected;
 volatile unsigned Observe,SourceKnown,SourceRequested,NotificationFault;
 unsigned Poisoned,WriteAuthorized;
 uint32_t Opcode,Property,Value,RemoteStatus;
 uint32_t Packet[7]; /* Static owner state: transport may retain until TX done. */
 /* Failures: transactions that may still have a reply in flight (upper bound).
  * Closed: a channel close was attempted; nothing may be sent afterwards. */
 unsigned Failures,Closed,SpareUsed,OffAttempts,OffConfirmed,Sent;
 uint32_t LastOffMicrovolts;
 uint32_t Spare[PAD2_UP_SPARES][7];
} PAD2_UP_STATE;
typedef struct {
 void *Context;
 int (*Ready)(void *);
 uint64_t (*Send)(void *,const void *,size_t);
 uint64_t (*Poll)(void *);
 int (*TxDone)(void *);
 void (*Wait)(void *);
} PAD2_UP_IO;
static uint32_t Pad2UpRead32(const unsigned char *p) {
 return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
/* 0=not ours: preserve original native RX ownership. 1=ours: adapter consumes
 * with native_rx_done exactly once, including malformed matching replies. */
static int Pad2UpReceive(PAD2_UP_STATE *s,const void *data,size_t bytes) {
 const unsigned char *p=data;
 if(!p||bytes<12||Pad2UpRead32(p)!=0x800a)return 0;
 uint32_t type=Pad2UpRead32(p+4),opcode=Pad2UpRead32(p+8);
 if(s->Observe&&type==2&&opcode==7) {
  if(bytes!=16){s->NotificationFault=1;return 1;}
  uint32_t code=Pad2UpRead32(p+12);
  if(code!=0x50&&code!=0x51)return 0;
  s->SourceRequested=code==0x50;s->SourceKnown=1;return 1;
 }
 if(!s->Active||opcode!=s->Opcode)return 0;
 if(s->Opcode==4) {
  /* Original kernel sends type2; accept matching type1/2 acknowledgements
   * only in the two bounded no-property layouts. Hardware layout unqualified. */
  if(type!=1&&type!=2)return 0;
  if((bytes!=12&&bytes!=16)||(bytes==16&&Pad2UpRead32(p+12)!=0))s->Rejected=1;
  else{s->Value=0;s->RemoteStatus=0;s->Reply=1;}
  return 1;
 }
 if(type!=1)return 0;
 if(bytes!=24){s->Rejected=1;return 1;}
 if(Pad2UpRead32(p+12)!=s->Property){s->Rejected=1;return 1;}
 /* Duplicate replies must agree; do not allow a later packet to repair error. */
 uint32_t value=Pad2UpRead32(p+16),status=Pad2UpRead32(p+20);
 if(s->Reply&&(value!=s->Value||status!=s->RemoteStatus))s->Rejected=1;
 s->Value=value;s->RemoteStatus=status;s->Reply=1;
 return 1;
}
/* One bounded transaction on a caller-owned packet. Any failure poisons the session
 * and counts one possibly outstanding reply. */
static uint64_t Pad2UpTransact(PAD2_UP_STATE *s,const PAD2_UP_IO *io,uint32_t *packet,
 uint32_t opcode,uint32_t id,uint32_t value,size_t bytes,uint32_t *result) {
 s->Reply=0;s->Rejected=0;s->Value=0;s->RemoteStatus=0;
 s->Opcode=opcode;s->Property=id;
 packet[0]=0x800a;packet[1]=opcode==4?2:1;packet[2]=opcode;
 packet[3]=0;packet[4]=id;packet[5]=value;packet[6]=0;
 if(opcode==4){s->Observe=1;s->SourceKnown=0;s->SourceRequested=0;s->NotificationFault=0;}
 s->Active=1;
 s->Sent=0;
 uint64_t status=io->Send(io->Context,packet,bytes);
 s->Sent=!status; /* accepted for transmission */
 if(!status) {
  status=PAD2_UP_TIMEOUT;
  for(unsigned i=0;i<100;++i) {
   if(!io->Ready(io->Context)){status=PAD2_UP_DEVICE;break;}
   uint64_t poll=io->Poll(io->Context);
   if(poll){status=poll;break;}
   if(!io->Ready(io->Context)){status=PAD2_UP_DEVICE;break;}
   if(s->Rejected||s->NotificationFault){status=PAD2_UP_DATA;break;}
   if(s->Reply&&io->TxDone(io->Context)) {
    status=s->RemoteStatus?PAD2_UP_DEVICE:0;
    if(!status)*result=s->Value;
    break;
   }
   io->Wait(io->Context);
  }
 }
 s->Active=0;
 /* A failed transaction is terminal: no same-opcode response can be safely
  * correlated with a later request because this ABI has no sequence number. */
 if(status){s->Poisoned=1;s->Failures++;}
 return status;
}
/* Emergency boost-off for a poisoned session: the one request still admitted.
 * Turning boost off is idempotent and is what the stock kernel would send after a
 * timed-out write (it never poisons). Its reply cannot be correlated, so success is
 * judged only by VBUS: n+1 consecutive successful reads at or below 0.8 V, all sent
 * after the off, where n bounds the replies still in flight. A late reply can shift
 * the read chain by at most n, so the last read answers a post-off request. This
 * assumes at most one reply per request; idle polls before each read flush strays.
 * Any read failure ends the attempt unconfirmed. Never after a close attempt. */
static uint64_t Pad2UpEmergencyOff(PAD2_UP_STATE *s,const PAD2_UP_IO *io,
 PAD2_UP_VARIANT variant,uint32_t *result) {
 if(s->Active||s->Closed||!s->WriteAuthorized)return PAD2_UP_DENIED;
 if(s->OffConfirmed){*result=0;return 0;} /* nothing can turn boost on once poisoned */
 if(!io->Ready(io->Context))return PAD2_UP_NOT_READY;
 if(s->SpareUsed>=PAD2_UP_SPARES)return PAD2_UP_DENIED;
 s->OffAttempts++;
 /* A latched notification fault must not block the cut itself: stop observing source
  * notices (source polling is already refused once poisoned) and clear the latch, so
  * only a fault during this attempt's own transactions counts. */
 s->Observe=0;s->NotificationFault=0;
 uint32_t ignored=0,uv=0;
 uint64_t status=Pad2UpTransact(s,io,s->Spare[s->SpareUsed++],variant==Pad2UpLegacy?0x33:0x300,
  variant==Pad2UpLegacy?0x18:0x13,0,24,&ignored);
 /* VBUS can only confirm an off that was actually handed to the transport. */
 if(!s->Sent)return status?status:PAD2_UP_DEVICE;
 unsigned need=s->Failures+1,low=0;
 for(unsigned r=0;r<PAD2_UP_OFF_READS&&low<need;++r) {
  if(s->SpareUsed>=PAD2_UP_SPARES||!io->Ready(io->Context))return PAD2_UP_DEVICE;
  /* Drain: replies that arrive while no transaction is active go to the native owner,
   * so stray or duplicated earlier replies are flushed before each read. */
  for(unsigned w=0;w<PAD2_UP_OFF_GAP_TICKS;++w){
   if(io->Poll(io->Context)||!io->Ready(io->Context))return PAD2_UP_DEVICE;
   io->Wait(io->Context);
  }
  uv=0;
  if(Pad2UpTransact(s,io,s->Spare[s->SpareUsed++],0x32,1,0,24,&uv))return PAD2_UP_DEVICE;
  s->LastOffMicrovolts=uv;
  low=uv<=PAD2_UP_OFF_LOW_UV?low+1:0;
  /* A failed read raised Failures and returned above, so need is unchanged here. */
 }
 if(low<need)return PAD2_UP_DEVICE;
 s->OffConfirmed=1;*result=0;return 0;
}
static uint64_t Pad2UpRequest(PAD2_UP_STATE *s,const PAD2_UP_IO *io,
 PAD2_UP_VARIANT variant,PAD2_UP_PROPERTY property,unsigned set,uint32_t value,uint32_t *result) {
 int off=set==1&&property==Pad2UpBoost&&value==0;
 if(s->Active)return PAD2_UP_DENIED;
 if(s->Poisoned) {
  if(!off||!io||!io->Ready||!io->Send||!io->Poll||!io->TxDone||!io->Wait||!result||
     (variant!=Pad2UpLegacy&&variant!=Pad2UpVendor))return PAD2_UP_DENIED;
  return Pad2UpEmergencyOff(s,io,variant,result);
 }
 if(s->Closed)return PAD2_UP_DENIED;
 if(!io||!io->Ready||!io->Send||!io->Poll||!io->TxDone||!io->Wait||!result)return PAD2_UP_INVALID;
 if(variant!=Pad2UpLegacy&&variant!=Pad2UpVendor)return PAD2_UP_INVALID;
 if(set>1)return PAD2_UP_INVALID;
 uint32_t id=0,opcode=0;size_t bytes=24;
 if(!set&&property==Pad2UpSubscribe){opcode=4;bytes=28;}
 else if(!set&&property==Pad2UpVoltage){id=1;opcode=0x32;} /* USB voltage is always USB psy. */
 else {
  opcode=variant==Pad2UpLegacy?(set?0x33:0x32):(set?0x300:0x301);
  if(!set&&property==Pad2UpSwitch)id=variant==Pad2UpLegacy?0x12:0x0d;
  else if(set&&property==Pad2UpApControl)id=variant==Pad2UpLegacy?0x11:0x0c;
  else if(set&&property==Pad2UpBoost)id=variant==Pad2UpLegacy?0x18:0x13;
  else if(property==Pad2UpTypeC)id=variant==Pad2UpLegacy?0x16:0x11;
  else if(!set&&property==Pad2UpCid)id=variant==Pad2UpLegacy?0x15:0x10;
  else if(set&&property==Pad2UpCurrent)id=variant==Pad2UpLegacy?0x40:0x3b;
  else return PAD2_UP_INVALID;
 }
 if(set&&(!s->WriteAuthorized||
   (property==Pad2UpCurrent?value!=500:property==Pad2UpTypeC?value>3:value>1)))return PAD2_UP_DENIED;
 if(!set&&value)return PAD2_UP_INVALID;
 if(!io->Ready(io->Context))return PAD2_UP_NOT_READY;
 uint64_t status=Pad2UpTransact(s,io,s->Packet,opcode,id,value,bytes,result);
 /* An off whose own transaction failed may not have been delivered: confirm it. */
 if(status&&off)return Pad2UpEmergencyOff(s,io,variant,result);
 return status;
}
#endif

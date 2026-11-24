#ifndef PAD2_SHUTDOWN_DELIVERY_H
#define PAD2_SHUTDOWN_DELIVERY_H
#include <stdint.h>
#include <stddef.h>
#define PAD2_SD_ERROR (UINT64_C(1)<<63)
#define PAD2_SD_NOT_READY (PAD2_SD_ERROR|6)
#define PAD2_SD_DEVICE_ERROR (PAD2_SD_ERROR|7)
#define PAD2_SD_TIMEOUT (PAD2_SD_ERROR|18)
typedef struct {
 volatile unsigned Active, Ack, Rejected;
 volatile uint64_t ReceiveStatus;
} PAD2_SD_STATE;
typedef struct {
 void *Context;
 int (*Ready)(void *);
 uint64_t (*Send)(void *,const void *,size_t);
 uint64_t (*Poll)(void *);
 int (*TxDone)(void *);
 void (*Wait)(void *);
} PAD2_SD_IO;
static uint32_t Pad2Sd32(const unsigned char *p) {
 return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
/* Header-only ACK or header plus zero status. Unknown layouts fail closed.
 * An unrelated response must never permit power-off. */
static int Pad2SdMatches(const void *data,size_t bytes) {
 const unsigned char *p=data;
 return p && bytes>=12 && Pad2Sd32(p)==0x800a && Pad2Sd32(p+4)==1 && Pad2Sd32(p+8)==0x47;
}
static void Pad2SdReceive(PAD2_SD_STATE *s,const void *data,size_t bytes) {
 const unsigned char *p=data;
 if(!s->Active || !Pad2SdMatches(data,bytes))return;
 if((bytes!=12 && bytes!=16) || (bytes==16 && Pad2Sd32(p+12)!=0))s->Rejected=1;
 else s->Ack=1;
}
/* Packet has static lifetime: a timed-out transport must not retain stack data.
 * Caller must stop for physical reset after any failure, not launch an OS. */
static uint64_t Pad2SdDeliver(PAD2_SD_STATE *s,const PAD2_SD_IO *io) {
 static const uint32_t packet[3]={0x800a,1,0x47};
 s->Ack=0;s->Rejected=0;s->ReceiveStatus=0;s->Active=0;
 if(!io->Ready(io->Context))return PAD2_SD_NOT_READY;
 s->Active=1;
 uint64_t status=io->Send(io->Context,packet,sizeof(packet));
 if(status)goto done;
 status=PAD2_SD_TIMEOUT;
 for(unsigned i=0;i<100;++i) {
  if(!io->Ready(io->Context)){status=PAD2_SD_DEVICE_ERROR;break;}
  uint64_t polled=io->Poll(io->Context);
  if(polled){status=polled;break;}
  if(s->ReceiveStatus){status=s->ReceiveStatus;break;}
  if(s->Rejected){status=PAD2_SD_DEVICE_ERROR;break;}
  if(s->Ack && io->TxDone(io->Context)){status=0;break;}
  io->Wait(io->Context);
 }
 done:s->Active=0;return status;
}
#endif

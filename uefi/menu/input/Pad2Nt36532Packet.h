/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Packet interpretation only; no SPI, GPIO, firmware or input publication.
 * Protocol facts checked against the pinned public Pad2 driver and SPI wrapper.
 * Never infer F1 from a plausible coordinate: the caller must read FW info.
 */
#ifndef PAD2_NT36532_PACKET_H
#define PAD2_NT36532_PACKET_H
#include <stddef.h>
#include <stdint.h>
#define PAD2_NT_POINTS_BYTES 121u
#define PAD2_NT_WIRE_BYTES 122u
#define PAD2_NT_FWINFO_BYTES 39u
#define PAD2_NT_HIGH_RES 0xf1u
typedef enum {
 Pad2NtOk,Pad2NtArgument,Pad2NtLength,Pad2NtProtocol,Pad2NtConfig,
 Pad2NtChecksum,Pad2NtPenChecksum,Pad2NtRecovery,Pad2NtWatchdog,
 Pad2NtCancel,Pad2NtContactId,Pad2NtDuplicateId,Pad2NtCoordinates,
 Pad2NtUnknownStatus,Pad2NtPenEvent,Pad2NtUnknownPenFormat
} PAD2_NT_RESULT;
typedef struct {uint16_t X,Y;uint8_t Width,Status;} PAD2_NT_POINT;
typedef struct {uint16_t Mask;uint8_t Count,Reserved;PAD2_NT_POINT Point[10];} PAD2_NT_FRAME;
/* Counts, as in the Pad2 DTS and input_set_abs_params(max - 1), not inclusive
 * maxima. Bounds/orientation still require physical calibration. */
typedef struct {uint32_t XCount,YCount;unsigned Protocol,PenEnabled;} PAD2_NT_CONFIG;
typedef struct {uint16_t Product;uint8_t Version,Protocol,SubVersion;} PAD2_NT_INFO;
static inline void Pad2NtClear(void *out,size_t bytes){
 if(out)for(size_t i=0;i<bytes;++i)((uint8_t *)out)[i]=0;
}
/* Normalized command slot at index0 is not part of the data checksum. */
static inline PAD2_NT_RESULT Pad2NtReadInfo(const uint8_t *p,size_t bytes,PAD2_NT_INFO *out){
 Pad2NtClear(out,sizeof(*out));
 if(!p||!out)return Pad2NtArgument;
 if(bytes!=PAD2_NT_FWINFO_BYTES)return Pad2NtLength;
 if((unsigned)p[1]+p[2]!=255u)return Pad2NtChecksum;
 if(p[13]!=PAD2_NT_HIGH_RES)return Pad2NtProtocol;
 out->Version=p[1];out->Protocol=p[13];out->SubVersion=p[14];
 out->Product=(uint16_t)((uint16_t)p[36]<<8|p[35]);
 return Pad2NtOk;
}
static inline PAD2_NT_RESULT Pad2NtDecode(const uint8_t *p,size_t bytes,
 const PAD2_NT_CONFIG *cfg,PAD2_NT_FRAME *out){
 Pad2NtClear(out,sizeof(*out));
 if(!p||!cfg||!out)return Pad2NtArgument;
 if(bytes!=PAD2_NT_POINTS_BYTES)return Pad2NtLength;
 if(cfg->Protocol!=PAD2_NT_HIGH_RES)return Pad2NtProtocol;
 if(!cfg->XCount||!cfg->YCount||cfg->XCount>65536u||cfg->YCount>65536u||cfg->PenEnabled>1)
  return Pad2NtConfig;
 unsigned recovery=1,watchdog=1;
 for(unsigned i=1;i<=6;++i){if(p[i]!=0x77)recovery=0;if(p[i]!=0xfd&&p[i]!=0xfe)watchdog=0;}
 if(recovery)return Pad2NtRecovery;
 if(watchdog)return Pad2NtWatchdog;
 uint8_t sum=0;
 for(unsigned i=1;i<=65;++i)sum=(uint8_t)(sum+p[i]);
 if(sum)return Pad2NtChecksum;
 if(cfg->PenEnabled){
  sum=0;for(unsigned i=66;i<80;++i)sum=(uint8_t)(sum+p[i]);
  if(sum)return Pad2NtPenChecksum;
  if(p[66]==1||p[66]==0xf0)return Pad2NtPenEvent;
  if(p[66]!=0xff)return Pad2NtUnknownPenFormat;
 }
 PAD2_NT_FRAME frame={0};uint16_t seen=0;
 for(unsigned i=0;i<10;++i){
  unsigned pos=1+6*i,header=p[pos],id=header>>3,status=header&7;
  if(header==0||header==0xff)continue;
  /* FOD, palm and hold are not a validated finger-release gesture. The first
   * hardware event capture must establish normal lift encoding before use. */
  if(status==3||status==5||status==6)return Pad2NtCancel;
  if(!id||id>10)return Pad2NtContactId;
  uint16_t bit=(uint16_t)(1u<<(id-1));
  if(seen&bit)return Pad2NtDuplicateId;
  seen|=bit;
  if(!status)continue;
  if(status!=1&&status!=2)return Pad2NtUnknownStatus;
  uint16_t x=(uint16_t)((uint16_t)p[pos+1]<<8|p[pos+2]);
  uint16_t y=(uint16_t)((uint16_t)p[pos+3]<<8|p[pos+4]);
  if(x>=cfg->XCount||y>=cfg->YCount)return Pad2NtCoordinates;
  frame.Point[id-1].X=x;frame.Point[id-1].Y=y;
  frame.Point[id-1].Width=p[pos+5]?p[pos+5]:1;
  frame.Point[id-1].Status=(uint8_t)status;frame.Mask|=bit;frame.Count++;
 }
 *out=frame;
 return Pad2NtOk;
}
/* A raw full-duplex read contains a command response at wire[0], a dummy at
 * wire[1], then120 event bytes. OEM CTP_SPI_READ copies wire[2..] to point[1..].
 * Using wire+1 supplies an equivalent ignored index0 without copying. */
static inline PAD2_NT_RESULT Pad2NtDecodeWire(const uint8_t *wire,size_t bytes,
 const PAD2_NT_CONFIG *cfg,PAD2_NT_FRAME *out){
 if(!wire){Pad2NtClear(out,sizeof(*out));return Pad2NtArgument;}
 if(bytes!=PAD2_NT_WIRE_BYTES){Pad2NtClear(out,sizeof(*out));return Pad2NtLength;}
 return Pad2NtDecode(wire+1,bytes-1,cfg,out);
}
#endif

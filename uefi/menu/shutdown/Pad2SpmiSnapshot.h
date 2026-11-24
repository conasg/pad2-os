/* Read-only acquisition for the exact pinned SPMIDxe profile. No MMIO, native
 * linked-table calls, PMIC operations, table patches or shutdown actions.
 * ReadChecked MUST validate the current memory map before copying each range.
 * Environment MUST validate current TPL, PMIC/transport identities and lifetime.
 * These platform functions are not implemented by this offline component.
 */
#ifndef PAD2_SPMI_SNAPSHOT_H
#define PAD2_SPMI_SNAPSHOT_H
#include "Pad2ShutdownIrqBinding.h"
#include "Pad2SpmiCodePins.h"
enum {Pad2SnapNone,Pad2SnapArguments,Pad2SnapEnvironment,Pad2SnapReadFailed,
      Pad2SnapCode,Pad2SnapLayout,Pad2SnapChanged};
typedef struct {
 void *Context;uint64_t Base;size_t ImageSize;
 uint64_t (*Environment)(void *);
 uint64_t (*ReadChecked)(void *,uint64_t,size_t,void *,size_t *);
} PAD2_SPMI_SOURCE;
typedef struct {unsigned Failure,Bus,Reads;size_t Offset;uint64_t Status;} PAD2_SPMI_DIAG;
static uint64_t Pad2SnapFail(PAD2_SPMI_DIAG *d,unsigned reason,size_t offset,uint64_t s){
 d->Failure=reason;d->Offset=offset;d->Status=s;return s?s:PAD2_IRQ_DATA;
}
static uint64_t Pad2SnapRead(const PAD2_SPMI_SOURCE *s,PAD2_SPMI_DIAG *d,
 size_t offset,size_t size,void *out){
 if(offset>s->ImageSize||size>s->ImageSize-offset||offset>UINT64_MAX-s->Base||
    size>UINT64_MAX-(s->Base+offset))return Pad2SnapFail(d,Pad2SnapLayout,offset,0);
 size_t copied=0;++d->Reads;
 uint64_t status=s->ReadChecked(s->Context,s->Base+offset,size,out,&copied);
 if(status||copied!=size)return Pad2SnapFail(d,Pad2SnapReadFailed,offset,status);
 return 0;
}
static uint16_t Pad2SnapW(const uint8_t *p){return (uint16_t)((unsigned)p[0]|((unsigned)p[1]<<8));}
static uint64_t Pad2SnapQ(const uint8_t *p){uint64_t v=0;for(unsigned i=0;i<8;++i)v|=(uint64_t)p[i]<<(8*i);return v;}
static uint64_t Pad2SnapPass(const PAD2_SPMI_SOURCE *s,PAD2_IRQ_SNAPSHOT *out,PAD2_SPMI_DIAG *d){
 uint64_t status=s->Environment(s->Context);
 if(status)return Pad2SnapFail(d,Pad2SnapEnvironment,0,status);
 uint8_t bytes[256];
 for(size_t i=0;i<sizeof(Pad2SpmiCodePins)/sizeof(*Pad2SpmiCodePins);++i){
  PAD2_SPMI_CODE_PIN pin=Pad2SpmiCodePins[i];
  if(pin.Size>sizeof(bytes))return Pad2SnapFail(d,Pad2SnapCode,pin.Offset,0);
  status=Pad2SnapRead(s,d,pin.Offset,pin.Size,bytes);if(status)return status;
  if(memcmp(bytes,pin.Bytes,pin.Size))return Pad2SnapFail(d,Pad2SnapCode,pin.Offset,0);
 }
 status=Pad2SnapRead(s,d,0x72e8,1,bytes);if(status)return status;
 if(bytes[0]!=1)return Pad2SnapFail(d,Pad2SnapLayout,0x72e8,0);
 status=Pad2SnapRead(s,d,0x7658,8,bytes);if(status)return status;
 if(Pad2SnapQ(bytes)!=s->Base+0x71f0)return Pad2SnapFail(d,Pad2SnapLayout,0x7658,0);
 status=Pad2SnapRead(s,d,0x71f0,32,bytes);if(status)return status;
 if(bytes[0]!=0||bytes[18]!=2||Pad2SnapQ(bytes+24)!=s->Base+0x7160)
  return Pad2SnapFail(d,Pad2SnapLayout,0x71f0,0);
 for(unsigned bus=0;bus<2;++bus){
  size_t at=bus?0x71a8:0x7160,cap=bus?0x7148:0x7124;
  size_t heads=bus?0x8d70:0x7670,records=bus?0x8f70:0x7870;
  unsigned count=bus?128:896,groups=bus?8:24;d->Bus=bus;
  status=Pad2SnapRead(s,d,at,72,bytes);if(status)return status;
  if(bytes[16]!=bus||bytes[23]||Pad2SnapQ(bytes+24)!=s->Base+heads||
     Pad2SnapQ(bytes+32)!=s->Base+records||Pad2SnapQ(bytes+40)!=s->Base+0x7110||
     Pad2SnapQ(bytes+48)!=s->Base+cap)
   return Pad2SnapFail(d,Pad2SnapLayout,at,0);
  status=Pad2SnapRead(s,d,cap,14,bytes);if(status)return status;
  if(Pad2SnapW(bytes)!=count||Pad2SnapW(bytes+8)!=10||Pad2SnapW(bytes+12)!=groups)
   return Pad2SnapFail(d,Pad2SnapLayout,cap,0);
  PAD2_IRQ_BUS_SNAPSHOT *m=&out->Buses[bus];
  m->ChannelCount=(uint16_t)count;m->CurrentOwner=0;
  status=Pad2SnapRead(s,d,heads,sizeof(m->Heads),m->Heads);if(status)return status;
  status=Pad2SnapRead(s,d,records,count*6,m->Records);if(status)return status;
  status=Pad2SnapRead(s,d,0x7110,sizeof(m->Owners),m->Owners);if(status)return status;
 }
 if(!Pad2BindingShape(out))return Pad2SnapFail(d,Pad2SnapLayout,0,0);
 status=s->Environment(s->Context);
 return status?Pad2SnapFail(d,Pad2SnapEnvironment,0,status):0;
}
static uint64_t Pad2SpmiSnapshot(const PAD2_SPMI_SOURCE *s,PAD2_IRQ_SNAPSHOT *out,
 PAD2_IRQ_SNAPSHOT *scratch,PAD2_SPMI_DIAG *d){
 if(!d)return PAD2_IRQ_DATA;
 memset(d,0,sizeof(*d));
 if(!s||!s->Environment||!s->ReadChecked||!out||!scratch||out==scratch||
    !s->Base||s->ImageSize<0x9278||s->ImageSize>UINT64_MAX-s->Base)
  return Pad2SnapFail(d,Pad2SnapArguments,0,0);
 memset(out,0,sizeof(*out));memset(scratch,0,sizeof(*scratch));
 uint64_t status=Pad2SnapPass(s,out,d);
 if(!status)status=Pad2SnapPass(s,scratch,d);
 if(!status&&!Pad2BindingSame(out,scratch))status=Pad2SnapFail(d,Pad2SnapChanged,0,0);
 if(status){memset(out,0,sizeof(*out));memset(scratch,0,sizeof(*scratch));}
 return status;
}
#endif

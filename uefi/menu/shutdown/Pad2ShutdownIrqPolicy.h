#ifndef PAD2_SHUTDOWN_IRQ_POLICY_H
#define PAD2_SHUTDOWN_IRQ_POLICY_H
/* Offline-qualified component only: not enabled in the firmware menu.
 * Restore only native-eligible peripheral IRQ cleanup, without unpatching the
 * global PMIC transport or touching D1/D2/D3/reset-type/wake-source registers.
 * Actual runtime identity/ownership/TPL validation is a mandatory callback.
 * No callbacks are assumed bounded merely because this policy has a budget.
 * Completed means peripheral phase only. The native controller IRQ-ack step,
 * platform quiescence and final power-off are NOT implemented by this policy.
 * No production runtime adapter exists; this must not authorize SYSTEM_OFF.
 */
#include "Pad2ShutdownTypes.h"
#define PAD2_IRQ_ERROR (UINT64_C(1)<<63)
#define PAD2_IRQ_DENIED (PAD2_IRQ_ERROR|15)
#define PAD2_IRQ_DATA (PAD2_IRQ_ERROR|33)
#define PAD2_IRQ_DEVICE (PAD2_IRQ_ERROR|7)
#define PAD2_IRQ_MAX 72
typedef struct {uint8_t Bus,Slave;uint16_t Peripheral;} PAD2_IRQ_TARGET;
#include "Pad2NativeIrqTargets.h"
typedef struct {
 void *Context;
 uint64_t (*Validate)(void *); /* exact images, current ownership, TPL, transport */
 uint64_t (*Read)(void *,PAD2_IRQ_TARGET,uint16_t,uint8_t *,uint32_t *);
 uint64_t (*Write)(void *,PAD2_IRQ_TARGET,uint16_t,uint8_t);
} PAD2_IRQ_IO;
typedef struct {PAD2_IRQ_TARGET Target;uint8_t Enabled,Latched;} PAD2_IRQ_ROW;
typedef struct {
 PAD2_IRQ_ROW Rows[PAD2_IRQ_MAX];size_t Count;
 unsigned Prepared,Attempted,Completed,Reads,Writes,NeedsReset;
 uint64_t Status;
} PAD2_IRQ_PLAN;
static int Pad2IrqAllowed(PAD2_IRQ_TARGET t){
 for(size_t i=0;i<sizeof(Pad2NativeIrqTargets)/sizeof(*Pad2NativeIrqTargets);++i){
  PAD2_IRQ_TARGET a=Pad2NativeIrqTargets[i];
  if(t.Bus==a.Bus&&t.Slave==a.Slave&&t.Peripheral==a.Peripheral)return 1;
 }
 return 0;
}
static uint64_t Pad2IrqRead(const PAD2_IRQ_IO *o,PAD2_IRQ_PLAN *p,
 PAD2_IRQ_TARGET t,uint16_t offset,uint8_t *value){
 uint32_t n=0;*value=0xff;++p->Reads;
 uint64_t s=o->Read(o->Context,t,(uint16_t)(t.Peripheral+offset),value,&n);
 return s?s:n==1?0:PAD2_IRQ_DATA;
}
static uint64_t Pad2IrqPrepare(const PAD2_IRQ_IO *o,const PAD2_IRQ_TARGET *targets,
 size_t count,PAD2_IRQ_PLAN *p){
 if(!p)return PAD2_IRQ_DATA;
 memset(p,0,sizeof(*p));
 if(!o||!o->Validate||!o->Read||!o->Write||!targets||!count||count>PAD2_IRQ_MAX)
  return p->Status=PAD2_IRQ_DATA;
 for(size_t i=0;i<count;++i){
  if(!Pad2IrqAllowed(targets[i]))return p->Status=PAD2_IRQ_DENIED;
  for(size_t j=0;j<i;++j)
   if(targets[i].Bus==targets[j].Bus&&targets[i].Slave==targets[j].Slave&&targets[i].Peripheral==targets[j].Peripheral)
    return p->Status=PAD2_IRQ_DATA;
 }
 uint64_t s=o->Validate(o->Context);if(s)return p->Status=s;
 for(size_t i=0;i<count;++i){
  p->Rows[i].Target=targets[i];
  s=Pad2IrqRead(o,p,targets[i],0x15,&p->Rows[i].Enabled);if(s)return p->Status=s;
  s=Pad2IrqRead(o,p,targets[i],0x18,&p->Rows[i].Latched);if(s)return p->Status=s;
 }
 s=o->Validate(o->Context);if(s)return p->Status=s;
 p->Count=count;p->Prepared=1;return 0;
}
static uint64_t Pad2IrqExecute(const PAD2_IRQ_IO *o,PAD2_IRQ_PLAN *p,
 int owned,int ack,int tx,int rx){
 if(!p)return PAD2_IRQ_DATA;
 if(p->Attempted)return PAD2_IRQ_DENIED;
 p->Attempted=1;
 if(!o||!o->Validate||!o->Read||!o->Write||!p->Prepared||!p->Count||p->Count>PAD2_IRQ_MAX)
  return p->Status=PAD2_IRQ_DATA;
 if(owned!=1||ack!=1||tx!=1||rx!=1)return p->Status=PAD2_IRQ_DENIED;
 uint64_t s=o->Validate(o->Context);if(s)return p->Status=s;
 /* Qualify every target and re-read the entire snapshot before any mutation. */
 for(size_t i=0;i<p->Count;++i){
  PAD2_IRQ_ROW *r=&p->Rows[i];uint8_t e,l;
  if(!Pad2IrqAllowed(r->Target))return p->Status=PAD2_IRQ_DENIED;
  for(size_t j=0;j<i;++j){PAD2_IRQ_TARGET t=p->Rows[j].Target;
   if(t.Bus==r->Target.Bus&&t.Slave==r->Target.Slave&&t.Peripheral==r->Target.Peripheral)
    return p->Status=PAD2_IRQ_DATA;
  }
  s=Pad2IrqRead(o,p,r->Target,0x15,&e);if(s)return p->Status=s;
  s=Pad2IrqRead(o,p,r->Target,0x18,&l);if(s)return p->Status=s;
  if(e!=r->Enabled||l!=r->Latched)return p->Status=PAD2_IRQ_DATA;
 }
 s=o->Validate(o->Context);if(s)return p->Status=s;
 for(size_t i=0;i<p->Count;++i){
  PAD2_IRQ_ROW *r=&p->Rows[i];uint8_t v;
  if(r->Enabled){
   ++p->Writes;p->NeedsReset=1;
   s=o->Write(o->Context,r->Target,r->Target.Peripheral+0x16,r->Enabled);
   if(s)return p->Status=s;
  }
  s=Pad2IrqRead(o,p,r->Target,0x15,&v);if(s)return p->Status=s;
  if(v)return p->Status=PAD2_IRQ_DEVICE;
  s=Pad2IrqRead(o,p,r->Target,0x18,&v);if(s)return p->Status=s;
  if(v!=r->Latched)return p->Status=PAD2_IRQ_DATA;
  if(v){
   ++p->Writes;p->NeedsReset=1;
   s=o->Write(o->Context,r->Target,r->Target.Peripheral+0x14,v);
   if(s)return p->Status=s;
  }
  s=Pad2IrqRead(o,p,r->Target,0x18,&v);if(s)return p->Status=s;
  if(v)return p->Status=PAD2_IRQ_DEVICE;
 }
 p->Completed=1;return 0;
}
#endif

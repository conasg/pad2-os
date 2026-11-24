/* Offline composition of ownership snapshots and the peripheral IRQ policy.
 * Not linked into firmware. Platform snapshot acquisition and identity/TPL
 * validation remain mandatory external operations; this does not access MMIO
 * or authorize controller acknowledgement or SYSTEM_OFF.
 */
#ifndef PAD2_SHUTDOWN_IRQ_BINDING_H
#define PAD2_SHUTDOWN_IRQ_BINDING_H
#include "Pad2ShutdownIrqPolicy.h"
#include "Pad2SpmiOwnership.h"
typedef struct {
 uint16_t Heads[256],Owners[10],ChannelCount,CurrentOwner;
 uint8_t Records[896*6];
} PAD2_IRQ_BUS_SNAPSHOT;
typedef struct {PAD2_IRQ_BUS_SNAPSHOT Buses[2];} PAD2_IRQ_SNAPSHOT;
typedef struct {
 void *Context;
 /* Must verify current memory bounds, pinned images/code, static bus/caps,
  * no dynamic mapping, normal transport, current TPL and snapshot stability.
  * It copies data; no native linked-list walker may be invoked here. */
 uint64_t (*Snapshot)(void *,PAD2_IRQ_SNAPSHOT *);
 uint64_t (*Read)(void *,PAD2_IRQ_TARGET,uint16_t,uint8_t *,uint32_t *);
 uint64_t (*Write)(void *,PAD2_IRQ_TARGET,uint16_t,uint8_t);
} PAD2_IRQ_PLATFORM;
enum {Pad2BindingNone,Pad2BindingPlatform,Pad2BindingBadShape,
      Pad2BindingChanged,Pad2BindingOwnership,Pad2BindingTarget,
      Pad2BindingReadFailed,Pad2BindingWriteFailed,Pad2BindingPolicy};
typedef struct {
 PAD2_IRQ_PLATFORM Platform;
 PAD2_IRQ_SNAPSHOT Baseline,Scratch;
 PAD2_IRQ_TARGET Targets[PAD2_IRQ_MAX];size_t Count;
 unsigned Bound,ExecuteAllowed,Failure,FailureTarget;
 int MapStatus;
 uint64_t PlatformStatus;
 unsigned Snapshots,Reads,Writes;
 uint16_t LastAddress;uint8_t LastValue;uint32_t LastBytes;unsigned LastTarget;
 PAD2_IRQ_PLAN Plan;
} PAD2_IRQ_BINDING;
static uint64_t Pad2BindingFail(PAD2_IRQ_BINDING *b,unsigned reason,
 unsigned row,int map,uint64_t status){
 b->Failure=reason;b->FailureTarget=row;b->MapStatus=map;
 b->PlatformStatus=status;return status?status:PAD2_IRQ_DENIED;
}
static int Pad2BindingShape(const PAD2_IRQ_SNAPSHOT *s){
 for(unsigned bus=0;bus<2;++bus){
  const PAD2_IRQ_BUS_SNAPSHOT *m=&s->Buses[bus];
  if(m->ChannelCount!=(bus?128:896)||m->CurrentOwner!=0)return 0;
  for(unsigned i=0;i<10;++i)
   if(m->Owners[i]!=(i<8?(1U<<i):0))return 0;
 }
 return 1;
}
static int Pad2BindingSame(const PAD2_IRQ_SNAPSHOT *a,const PAD2_IRQ_SNAPSHOT *b){
 for(unsigned bus=0;bus<2;++bus){
  const PAD2_IRQ_BUS_SNAPSHOT *x=&a->Buses[bus],*y=&b->Buses[bus];
  if(x->ChannelCount!=y->ChannelCount||x->CurrentOwner!=y->CurrentOwner||
     memcmp(x->Heads,y->Heads,sizeof(x->Heads))||memcmp(x->Owners,y->Owners,sizeof(x->Owners))||
     memcmp(x->Records,y->Records,(size_t)x->ChannelCount*6))return 0;
 }
 return 1;
}
static uint64_t Pad2BindingValidate(void *context){
 PAD2_IRQ_BINDING *b=context;
 if(!b||!b->Platform.Snapshot||!b->Count||b->Count>PAD2_IRQ_MAX)return PAD2_IRQ_DATA;
 memset(&b->Scratch,0,sizeof(b->Scratch));
 ++b->Snapshots;
 uint64_t s=b->Platform.Snapshot(b->Platform.Context,&b->Scratch);
 if(s)return Pad2BindingFail(b,Pad2BindingPlatform,0,0,s);
 if(!Pad2BindingShape(&b->Scratch))return Pad2BindingFail(b,Pad2BindingBadShape,0,0,0);
 if(b->Bound&&!Pad2BindingSame(&b->Baseline,&b->Scratch))
  return Pad2BindingFail(b,Pad2BindingChanged,0,0,0);
 for(size_t i=0;i<b->Count;++i){
  PAD2_IRQ_TARGET t=b->Targets[i];
  if(!Pad2IrqAllowed(t)||t.Bus>1)return Pad2BindingFail(b,Pad2BindingTarget,(unsigned)i,0,0);
  PAD2_IRQ_BUS_SNAPSHOT *x=&b->Scratch.Buses[t.Bus];
  PAD2_SPMI_MAP m={x->Heads,256,x->Records,(size_t)x->ChannelCount*6,
                   x->Owners,10,x->ChannelCount,x->CurrentOwner};
  PAD2_SPMI_OWNERSHIP out;
  int result=Pad2SpmiOwnership(&m,t.Slave,(uint8_t)(t.Peripheral>>8),&out);
  if(result!=Pad2MapOk)return Pad2BindingFail(b,Pad2BindingOwnership,(unsigned)i,result,0);
 }
 if(!b->Bound){b->Baseline=b->Scratch;b->Bound=1;}
 return 0;
}
static int Pad2BindingTargetIndex(PAD2_IRQ_BINDING *b,PAD2_IRQ_TARGET t){
 for(size_t i=0;i<b->Count;++i){PAD2_IRQ_TARGET a=b->Targets[i];
  if(t.Bus==a.Bus&&t.Slave==a.Slave&&t.Peripheral==a.Peripheral)return (int)i;
 }
 return -1;
}
static uint64_t Pad2BindingRead(void *context,PAD2_IRQ_TARGET t,uint16_t address,
 uint8_t *value,uint32_t *bytes){
 PAD2_IRQ_BINDING *b=context;int index=Pad2BindingTargetIndex(b,t);
 if(!value||!bytes||index<0||(address!=t.Peripheral+0x15&&address!=t.Peripheral+0x18))
  return Pad2BindingFail(b,Pad2BindingTarget,0,0,0);
 uint64_t s=Pad2BindingValidate(b);if(s)return s;
 *value=0xff;*bytes=0;++b->Reads;b->LastAddress=address;b->LastTarget=(unsigned)index;
 s=b->Platform.Read(b->Platform.Context,t,address,value,bytes);
 b->LastValue=*value;b->LastBytes=*bytes;
 if(s)return Pad2BindingFail(b,Pad2BindingReadFailed,(unsigned)index,0,s);
 if(*bytes!=1)return Pad2BindingFail(b,Pad2BindingReadFailed,(unsigned)index,0,PAD2_IRQ_DATA);
 return 0;
}
static uint64_t Pad2BindingWrite(void *context,PAD2_IRQ_TARGET t,uint16_t address,uint8_t value){
 PAD2_IRQ_BINDING *b=context;int index=Pad2BindingTargetIndex(b,t);
 if(!b->ExecuteAllowed||index<0||!value||
    (address!=t.Peripheral+0x16&&address!=t.Peripheral+0x14))
  return Pad2BindingFail(b,Pad2BindingTarget,0,0,0);
 uint64_t s=Pad2BindingValidate(b);if(s)return s;
 ++b->Writes;b->LastAddress=address;b->LastValue=value;b->LastBytes=1;b->LastTarget=(unsigned)index;
 s=b->Platform.Write(b->Platform.Context,t,address,value);
 if(s)return Pad2BindingFail(b,Pad2BindingWriteFailed,(unsigned)index,0,s);
 return 0;
}
static PAD2_IRQ_IO Pad2BindingIo(PAD2_IRQ_BINDING *b){
 return (PAD2_IRQ_IO){b,Pad2BindingValidate,Pad2BindingRead,Pad2BindingWrite};
}
static uint64_t Pad2BindingPrepare(PAD2_IRQ_BINDING *b,const PAD2_IRQ_PLATFORM *o,
 const PAD2_IRQ_TARGET *targets,size_t count){
 if(!b)return PAD2_IRQ_DATA;
 memset(b,0,sizeof(*b));
 if(!o||!o->Snapshot||!o->Read||!o->Write||!targets||!count||count>PAD2_IRQ_MAX)return PAD2_IRQ_DATA;
 b->Platform=*o;b->Count=count;
 memcpy(b->Targets,targets,count*sizeof(*targets));
 PAD2_IRQ_IO io=Pad2BindingIo(b);
 return Pad2IrqPrepare(&io,b->Targets,count,&b->Plan);
}
static uint64_t Pad2BindingExecute(PAD2_IRQ_BINDING *b,int ack,int tx,int rx){
 if(!b)return PAD2_IRQ_DATA;
 PAD2_IRQ_IO io=Pad2BindingIo(b);b->ExecuteAllowed=1;
 uint64_t s=Pad2IrqExecute(&io,&b->Plan,b->Bound==1,ack,tx,rx);
 b->ExecuteAllowed=0;
 if(s&&!b->Failure)Pad2BindingFail(b,Pad2BindingPolicy,b->LastTarget,0,s);
 return s;
}
#endif

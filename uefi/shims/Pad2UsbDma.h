#ifndef PAD2_USB_DMA_H
#define PAD2_USB_DMA_H
#include <stdint.h>
#include <stddef.h>
#define PAD2_DMA_ERR (UINT64_C(1)<<63)
#define PAD2_DMA_INVALID (PAD2_DMA_ERR|2)
#define PAD2_DMA_UNSUPPORTED (PAD2_DMA_ERR|3)
#define PAD2_DMA_DEVICE (PAD2_DMA_ERR|7)
#define PAD2_DMA_NOMEM (PAD2_DMA_ERR|9)
#define PAD2_DMA_DATA (PAD2_DMA_ERR|33)
#define PAD2_DMA_SLOTS 64
enum {PAD2_DMA_UNUSED, PAD2_DMA_ACTIVE, PAD2_DMA_BUSY, PAD2_DMA_POISONED, PAD2_DMA_CACHED};
typedef struct {uintptr_t Owner,Host,Bounce,Token,AllocationOwner;size_t Bytes,Pages;unsigned Used,Operation;} PAD2_DMA_SLOT;
typedef struct {PAD2_DMA_SLOT Slot[PAD2_DMA_SLOTS];uintptr_t Generation;unsigned Poisoned;uint64_t Maps,Unmaps,LastStatus;size_t LastBytes;unsigned LastOperation;uint64_t Allocations,Frees,Reuses;} PAD2_DMA_STATE;
typedef struct {void *Context;uint64_t (*Allocate)(void *,uintptr_t,size_t,void **);uint64_t (*Free)(void *,uintptr_t,size_t,void *);void (*Fence)(void *);} PAD2_DMA_OPS;
static void Pad2DmaCopy(void *D,const void *S,size_t N){unsigned char *d=D;const unsigned char *s=S;for(size_t i=0;i<N;++i)d[i]=s[i];}
/* Native common buffers already use its uncached/WC allocator and retain the
 * original common-buffer map. Only ordinary streaming buffers use this path.
 * Copy IN as well as OUT before DMA so short transfers preserve untouched bytes.
 * Never invalidate caller cache lines that may contain adjacent live objects. */
static uint64_t Pad2DmaMap(PAD2_DMA_STATE *S,const PAD2_DMA_OPS *O,uintptr_t Owner,unsigned Operation,void *Host,size_t *Bytes,uint64_t *Device,void **Mapping){
 if(!S||!O||!O->Allocate||!O->Free||!O->Fence||!Owner||!Host||!Bytes||!Device||!Mapping)return PAD2_DMA_INVALID;
 if(Operation>1||!*Bytes||*Bytes>SIZE_MAX-4095||(uintptr_t)Host>UINTPTR_MAX-*Bytes)return PAD2_DMA_INVALID;
 if(S->Poisoned)return PAD2_DMA_DEVICE;
 S->Maps++;S->LastOperation=Operation;S->LastBytes=*Bytes;
 if(S->Generation>=UINTPTR_MAX/256)return S->LastStatus=PAD2_DMA_NOMEM;
 size_t Needed=(*Bytes+4095)/4096;
 PAD2_DMA_SLOT *Fit=NULL,*Unused=NULL,*Smallest=NULL;
 for(unsigned I=0;I<PAD2_DMA_SLOTS;++I){
  PAD2_DMA_SLOT *Slot=&S->Slot[I];
  if(Slot->Used==PAD2_DMA_UNUSED&&!Unused)Unused=Slot;
  if(Slot->Used!=PAD2_DMA_CACHED)continue;
  if(!Smallest||Slot->Pages<Smallest->Pages)Smallest=Slot;
  if(Slot->Pages>=Needed&&(!Fit||Slot->Pages<Fit->Pages))Fit=Slot;
 }
 PAD2_DMA_SLOT *R=Fit?Fit:(Unused?Unused:Smallest);
 if(!R)return S->LastStatus=PAD2_DMA_NOMEM;
 if(Fit){
  R->Used=PAD2_DMA_BUSY;
  S->Reuses++;
 }else{
  size_t Pages=16;
  while(Pages<Needed){
   if(Pages>SIZE_MAX/4096/2)return S->LastStatus=PAD2_DMA_NOMEM;
   Pages*=2;
  }
  R->Used=PAD2_DMA_BUSY;
  if(!Unused){
   S->Frees++;
   uint64_t Status=O->Free(O->Context,R->AllocationOwner,R->Pages,(void *)R->Bounce);
   if(Status){R->Used=PAD2_DMA_POISONED;S->Poisoned=1;return S->LastStatus=Status;}
   R->Bounce=0;R->Pages=0;
  }
  void *Buffer=NULL;
  S->Allocations++;
  uint64_t Status=O->Allocate(O->Context,Owner,Pages,&Buffer);
  if(Status){R->Used=PAD2_DMA_UNUSED;return S->LastStatus=Status;}
  if(!Buffer||((uintptr_t)Buffer&4095)||(uintptr_t)Buffer>UINTPTR_MAX-Pages*4096){
   S->Poisoned=1;R->Used=PAD2_DMA_POISONED;return S->LastStatus=PAD2_DMA_DATA;
  }
  R->AllocationOwner=Owner;R->Bounce=(uintptr_t)Buffer;R->Pages=Pages;
 }
 unsigned I=(unsigned)(R-S->Slot);
 void *Bounce=(void *)R->Bounce;
 R->Owner=Owner;R->Host=(uintptr_t)Host;R->Bytes=*Bytes;R->Operation=Operation;
 R->Token=(++S->Generation*256)|(I+1);Pad2DmaCopy(Bounce,Host,*Bytes);O->Fence(O->Context);
 R->Used=PAD2_DMA_ACTIVE;*Device=(uintptr_t)Bounce;*Mapping=(void *)R->Token;return S->LastStatus=0;
}
static uint64_t Pad2DmaUnmap(PAD2_DMA_STATE *S,const PAD2_DMA_OPS *O,uintptr_t Owner,void *Mapping){
 if(!S||!O||!O->Free||!O->Fence||!Owner||!Mapping)return PAD2_DMA_INVALID;
 PAD2_DMA_SLOT *R=NULL;for(unsigned I=0;I<PAD2_DMA_SLOTS;++I)if(S->Slot[I].Used==PAD2_DMA_ACTIVE&&S->Slot[I].Owner==Owner&&S->Slot[I].Token==(uintptr_t)Mapping){R=&S->Slot[I];break;}
 if(!R)return PAD2_DMA_INVALID;
 S->Unmaps++;S->LastOperation=R->Operation;S->LastBytes=R->Bytes;R->Used=PAD2_DMA_BUSY;
 O->Fence(O->Context);if(R->Operation==1)Pad2DmaCopy((void *)R->Host,(void *)R->Bounce,R->Bytes);
 /* Keep WC/XN pages out of the firmware pool while the cache has room. */
 R->Used=PAD2_DMA_CACHED;return S->LastStatus=0;
}
#endif

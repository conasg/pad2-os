/* Appended only to the exact pinned native PCI emulation image. Preserve all
 * original hardware/config/common-buffer methods. Streaming data use native
 * uncached buffers, with copy-back at the existing Unmap ownership boundary. */
#include "Pad2UsbDma.h"
extern uint64_t native_allocate(uintptr_t,unsigned,unsigned,size_t,void **,uint64_t);
extern uint64_t native_free(uintptr_t,size_t,void *);
extern uint64_t native_map(uintptr_t,unsigned,void *,size_t *,uint64_t *,void **);
extern uint64_t native_unmap(uintptr_t,void *);
static PAD2_DMA_STATE state;
static uint64_t allocate(void *C,uintptr_t Owner,size_t Pages,void **Buffer){(void)C;return native_allocate(Owner,0,4,Pages,Buffer,0);}
static uint64_t release(void *C,uintptr_t Owner,size_t Pages,void *Buffer){(void)C;return native_free(Owner,Pages,Buffer);}
static void fence(void *C){(void)C;__asm__ volatile("dsb sy" ::: "memory");}
uint64_t usb_dma_map(uintptr_t Owner,unsigned Operation,void *Host,size_t *Bytes,uint64_t *Device,void **Mapping){
 if(Operation==2)return native_map(Owner,Operation,Host,Bytes,Device,Mapping);
 PAD2_DMA_OPS O={0,allocate,release,fence};return Pad2DmaMap(&state,&O,Owner,Operation,Host,Bytes,Device,Mapping);
}
uint64_t usb_dma_unmap(uintptr_t Owner,void *Mapping){
 if(!Mapping)return native_unmap(Owner,Mapping);
 PAD2_DMA_OPS O={0,allocate,release,fence};return Pad2DmaUnmap(&state,&O,Owner,Mapping);
}
uint64_t usb_dma_diagnostics(uint64_t *D){
 if(!D)return PAD2_DMA_INVALID;
 D[0]=UINT64_C(0x50414432444d4131);D[1]=state.Maps;D[2]=state.Unmaps;D[3]=0;
 for(unsigned I=0;I<PAD2_DMA_SLOTS;++I)if(state.Slot[I].Used==1)D[3]++;
 D[4]=state.Poisoned;D[5]=state.LastStatus;D[6]=state.LastOperation;D[7]=state.LastBytes;return 0;
}

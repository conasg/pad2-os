/* VM fixture: apply the same streaming policy to real QEMU PCI I/O. Common
 * mappings delegate to the original VM provider; native behavior has its own
 * relocated ARM replay. QEMU is coherent, so this proves integration/lifetime. */
#include "Pad2UsbDma.h"
static PAD2_DMA_STATE mVmDma;
static EFI_PCI_IO_PROTOCOL_MAP mVmOriginalMap;
static EFI_PCI_IO_PROTOCOL_UNMAP mVmOriginalUnmap;
static VOID *mVmCommonMappings[128];
static uint64_t vmAllocate(void *C,uintptr_t Owner,size_t Pages,void **Out){(void)C;EFI_PCI_IO_PROTOCOL *P=(VOID *)Owner;return P->AllocateBuffer(P,AllocateAnyPages,EfiBootServicesData,Pages,Out,0);}
static uint64_t vmFree(void *C,uintptr_t Owner,size_t Pages,void *Buffer){(void)C;EFI_PCI_IO_PROTOCOL *P=(VOID *)Owner;return P->FreeBuffer(P,Pages,Buffer);}
static void vmFence(void *C){(void)C;__asm__ volatile("dsb sy" ::: "memory");}
static EFI_STATUS EFIAPI vmMap(EFI_PCI_IO_PROTOCOL *P,EFI_PCI_IO_PROTOCOL_OPERATION Op,VOID *Host,UINTN *Bytes,EFI_PHYSICAL_ADDRESS *Device,VOID **Mapping){
 if(Op==EfiPciIoOperationBusMasterCommonBuffer){EFI_STATUS S=mVmOriginalMap(P,Op,Host,Bytes,Device,Mapping);if(S!=EFI_SUCCESS||!*Mapping)return S;
  for(UINTN I=0;I<128;++I)if(!mVmCommonMappings[I]){mVmCommonMappings[I]=*Mapping;return S;}
  mVmOriginalUnmap(P,*Mapping);return EFI_OUT_OF_RESOURCES;
 }
 PAD2_DMA_OPS O={0,vmAllocate,vmFree,vmFence};return Pad2DmaMap(&mVmDma,&O,(uintptr_t)P,Op,Host,(size_t *)Bytes,(uint64_t *)Device,Mapping);
}
static EFI_STATUS EFIAPI vmUnmap(EFI_PCI_IO_PROTOCOL *P,VOID *Mapping){
 if(!Mapping)return EFI_SUCCESS;
 for(UINTN I=0;I<128;++I)if(mVmCommonMappings[I]==Mapping){mVmCommonMappings[I]=NULL;return mVmOriginalUnmap(P,Mapping);}
 PAD2_DMA_OPS O={0,vmAllocate,vmFree,vmFence};return Pad2DmaUnmap(&mVmDma,&O,(uintptr_t)P,Mapping);
}

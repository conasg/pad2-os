/* VM-only standard EFI child exercising a real memory-map/exit retry. */
#include <Uefi.h>
static VOID uart(CONST CHAR8 *s){volatile UINT32 *dr=(VOID *)0x09000000,*fr=(VOID *)0x09000018;while(*s){while(*fr&(1u<<5)){}*dr=(UINT8)*s++;}}
static VOID vm_exit(UINT64 status){UINT64 block[]={0x20026,status};register UINT64 x0 __asm__("x0")=0x20;register VOID *x1 __asm__("x1")=block;__asm__ volatile("hlt #0xf000" : "+r"(x0) : "r"(x1) : "memory");for(;;);}
EFI_STATUS EFIAPI EfiMain(EFI_HANDLE Image,EFI_SYSTEM_TABLE *System){
 EFI_BOOT_SERVICES *bs=System->BootServices;UINTN bytes=0,key=0,stride=0;UINT32 version=0;EFI_MEMORY_DESCRIPTOR *map=NULL;
 EFI_STATUS s=bs->GetMemoryMap(&bytes,NULL,&key,&stride,&version);if(s!=EFI_BUFFER_TOO_SMALL)return EFI_ABORTED;
 bytes+=32*stride;UINTN capacity=bytes;s=bs->AllocatePool(EfiLoaderData,capacity,(VOID **)&map);if(EFI_ERROR(s))return s;
 s=bs->GetMemoryMap(&bytes,map,&key,&stride,&version);if(EFI_ERROR(s))return s;
 s=bs->ExitBootServices(Image,key);if(s!=EFI_INVALID_PARAMETER)return EFI_ABORTED;
 /* Wrapper never called core on first attempt: ordinary services remain live. */
 System->ConOut->OutputString(System->ConOut,L"PAD2 FIRST EXIT REQUESTED FRESH MAP\r\n");
 bytes=capacity;s=bs->GetMemoryMap(&bytes,map,&key,&stride,&version);if(EFI_ERROR(s))return s;
 s=bs->ExitBootServices(Image,key);if(EFI_ERROR(s))return s;
 uart("PAD2 EXIT BOOT SERVICES RETRY PASS\r\n");vm_exit(0);return EFI_SUCCESS;
}

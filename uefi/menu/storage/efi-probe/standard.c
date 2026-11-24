/* VM-only adapter exercising the same discovery body against real EFI drivers. */
#include <Uefi.h>
#include <Protocol/BlockIo.h>
#include <Library/BaseMemoryLib.h>
#include <stdarg.h>
static EFI_SYSTEM_TABLE *System;
static EFI_BOOT_SERVICES *gBS;
static EFI_HANDLE gImageHandle;
static UINTN Stage;
static VOID Pad2Message(CHAR16 *s){System->ConOut->OutputString(System->ConOut,s);}
static VOID Pad2Trace(UINTN s,UINTN v){(void)v;Stage=s;}
static VOID CpuDeadLoop(VOID){
  Pad2Message(Stage==0xc6?L"PAD2 STANDARD VM PASS\r\n":L"PAD2 STANDARD VM FAIL\r\n");
  System->RuntimeServices->ResetSystem(EfiResetShutdown,Stage==0xc6?EFI_SUCCESS:EFI_ABORTED,0,NULL);
  for(;;){}
}
static VOID Pad2Stop(CHAR16 *s,EFI_STATUS status){(void)status;Stage=0xef;Pad2Message(L"PAD2 FAIL: ");Pad2Message(s);Pad2Message(L"\r\n");CpuDeadLoop();}
static VOID *AllocateAlignedPages(UINTN n,UINTN a){
  EFI_PHYSICAL_ADDRESS address=0;if(a!=4096)return NULL;
  return EFI_ERROR(gBS->AllocatePages(AllocateAnyPages,EfiBootServicesData,n,&address))?NULL:(VOID *)(UINTN)address;
}
static VOID FreeAlignedPages(VOID *p,UINTN n){gBS->FreePages((EFI_PHYSICAL_ADDRESS)(UINTN)p,n);}
static VOID FreePool(VOID *p){gBS->FreePool(p);}
/* Only %u is used by the shared body. Keep this VM logging adapter bounded. */
static UINTN UnicodeSPrint(CHAR16 *out,UINTN bytes,CONST CHAR16 *fmt,...){
  UINTN n=0,cap=bytes/2;va_list args;va_start(args,fmt);
  for(UINTN i=0;fmt[i] && n+1<cap;++i){
    if(fmt[i]=='%' && fmt[i+1]=='u'){
      UINT32 value=va_arg(args,UINT32);CHAR16 digits[10];UINTN k=0;
      do{digits[k++]=(CHAR16)('0'+value%10);value/=10;}while(value);
      while(k && n+1<cap)out[n++]=digits[--k];++i;
    }else out[n++]=fmt[i];
  }
  if(cap)out[n]=0;va_end(args);return n;
}
/* VM drivers already resident: this adapter tests discovery only, not ordering. */
#ifdef PAD2_TEST_DEFERRED
#include "../Pad2DeferredStorage.h"
#else
static VOID Pad2ActivateStandardStorage(VOID){}
#endif
#include "../Pad2StandardStorageProbe.h"
EFI_STATUS EFIAPI EfiMain(EFI_HANDLE image,EFI_SYSTEM_TABLE *system){
  gImageHandle=image;System=system;gBS=system->BootServices;
  EFI_GUID guid=EFI_BLOCK_IO_PROTOCOL_GUID;EFI_HANDLE *all=NULL,physical[8];UINTN count=0,n=0;
  EFI_STATUS status=gBS->LocateHandleBuffer(ByProtocol,&guid,NULL,&count,&all);
  if(EFI_ERROR(status))Pad2Stop(L"locate",status);
  for(UINTN i=0;i<count;++i){
    EFI_BLOCK_IO_PROTOCOL *io=NULL;status=gBS->HandleProtocol(all[i],&guid,(VOID **)&io);
    if(EFI_ERROR(status)||!io||!io->Media)Pad2Stop(L"media",EFI_DEVICE_ERROR);
    if(io->Media->LogicalPartition)continue;
#ifdef PAD2_VM_BOOTDISK
    if(io->Media->BlockSize==512)continue; /* Separate VM test-runner disk. */
#endif
    if(n==8 || !io->Media->ReadOnly || !io->Media->MediaPresent || io->Media->BlockSize!=4096)
      Pad2Stop(L"read-only 4K media",EFI_ACCESS_DENIED);
    physical[n++]=all[i];
  }
  gBS->FreePool(all);
  if(n!=1)Pad2Stop(L"one disposable VM disk",EFI_COMPROMISED_DATA);
  Pad2StandardStorageProbe(physical,n);
  return EFI_ABORTED;
}

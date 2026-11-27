/* First hardware discovery candidate: deliberately never returns to OS choice.
 * Restricted driver is an embedded, hash-pinned PE asset, not a dispatched FV
 * driver. Standard consumers, when enabled, are deferred until GPT validation.
 * No variable updates or storage-write calls.
 */
#include <Protocol/BlockIo.h>
#include "Pad2RestrictedDriver.h" /* PAD2_STOCK_UFS: unmodified platform UFSDxe */
STATIC EFI_BLOCK_IO_PROTOCOL *mPad2ReserveIo;
#ifdef PAD2_BOOT_DISK_ONLY
#include "Pad2BootDisk.h"
#endif
#ifdef PAD2_LINUX_FILE_BOOT
#define PAD2_STORAGE_RESULT EFI_HANDLE
#else
#define PAD2_STORAGE_RESULT VOID
#endif
#ifdef PAD2_STANDARD_STORAGE_PROBE
#include "Pad2DeferredStorage.h"
#include "Pad2StandardStorageProbe.h"
#endif

STATIC PAD2_STORAGE_RESULT Pad2StorageProbe(VOID) {
  EFI_GUID BlockGuid=EFI_BLOCK_IO_PROTOCOL_GUID;
  EFI_HANDLE Driver=NULL,*Handles=NULL;
  UINTN Count=0,I;
  EFI_STATUS Status;
#ifndef PAD2_STANDARD_STORAGE_PROBE
  UINTN Reads=0;
  CHAR16 Text[192];
  VOID *Buffer=NULL;
#endif
  if(gST->ConOut!=NULL) {
    gST->ConOut->ClearScreen(gST->ConOut);
    gST->ConOut->EnableCursor(gST->ConOut,FALSE);
    gST->ConOut->SetCursorPosition(gST->ConOut,0,0);
  }
#ifdef PAD2_LINUX_FILE_BOOT
  Pad2Message(L"Discovering read-only UEFI storage for Linux...\r\n");
#else
  Pad2Message(L"STORAGE READ TEST\r\nThis test stops here. Physical reset required.\r\n");
#endif
  Status=gBS->SetWatchdogTimer(0,0,0,NULL);
  if(EFI_ERROR(Status))Pad2Stop(L"Disable probe watchdog",Status);
  Pad2CheckDebugReservations();
  Status=gBS->LocateHandleBuffer(ByProtocol,&BlockGuid,NULL,&Count,&Handles);
  if(Status!=EFI_NOT_FOUND)Pad2Stop(L"Unexpected existing block devices",EFI_ACCESS_DENIED);
  if(Handles!=NULL)FreePool(Handles);
  Handles=NULL;Count=0;
  Pad2Trace(0xD0,sizeof(Pad2RestrictedDriver));
  Status=gBS->LoadImage(FALSE,gImageHandle,NULL,(VOID *)Pad2RestrictedDriver,
                        sizeof(Pad2RestrictedDriver),&Driver);
  Pad2Trace(0xD1,Status);
  if(EFI_ERROR(Status))Pad2Stop(L"Load read-only driver",Status);
  Pad2Message(L"Starting platform UFS driver (read-only media)...\r\n");
  Status=gBS->StartImage(Driver,NULL,NULL);
  Pad2Trace(0xD2,Status);
  if(EFI_ERROR(Status))Pad2Stop(L"Start read-only driver",Status);
  Status=gBS->LocateHandleBuffer(ByProtocol,&BlockGuid,NULL,&Count,&Handles);
  if(EFI_ERROR(Status))Pad2Stop(L"Enumerate physical storage",Status);
  {
    CHAR16 Summary[96];
    UnicodeSPrint(Summary,sizeof(Summary),L"Physical storage handles: %u\r\n",(UINT32)Count);
    Pad2Message(Summary);
  }
  if(!Count || Count>8)Pad2Stop(L"Storage handle count",EFI_COMPROMISED_DATA);
  Pad2Trace(0xD3,Count);
  /* Stock driver: mark every LUN read-only before anything reads or binds. */
  for(I=0;I<Count;++I) {
    EFI_BLOCK_IO_PROTOCOL *Io=NULL;
    Status=gBS->HandleProtocol(Handles[I],&BlockGuid,(VOID **)&Io);
    if(EFI_ERROR(Status) || Io==NULL || Io->Media==NULL)Pad2Stop(L"UFS LUN interface",EFI_DEVICE_ERROR);
    Io->Media->ReadOnly=TRUE;
    if(Io->Media->BlockSize==4096 && Io->Media->LastBlock==146431ULL) {
      if(mPad2ReserveIo!=NULL)Pad2Stop(L"Unique reserve LUN",EFI_COMPROMISED_DATA);
      mPad2ReserveIo=Io;
    }
  }
  /* Validate EVERY published device before issuing the first read. */
  for(I=0;I<Count;++I) {
    EFI_BLOCK_IO_PROTOCOL *Io=NULL;
    Status=gBS->HandleProtocol(Handles[I],&BlockGuid,(VOID **)&Io);
    if(EFI_ERROR(Status) || Io==NULL || Io->Media==NULL ||
       !Io->Media->ReadOnly || Io->Media->LogicalPartition ||
       !Io->Media->MediaPresent || Io->Media->BlockSize!=4096 ||
       Io->Media->LastBlock<1 || Io->Media->IoAlign>4096 ||
       (Io->Media->IoAlign && (Io->Media->IoAlign&(Io->Media->IoAlign-1))))
      Pad2Stop(L"Read-only physical media contract",EFI_ACCESS_DENIED);
  }
  Pad2Trace(0xD4,Count);
#ifdef PAD2_BOOT_DISK_ONLY
  Pad2SelectBootDisk(Handles,&Count);
#endif
#ifdef PAD2_STANDARD_STORAGE_PROBE
#ifdef PAD2_LINUX_FILE_BOOT
  return Pad2StandardStorageProbe(Handles,Count);
#else
  Pad2StandardStorageProbe(Handles,Count);
  for(;;)CpuDeadLoop();
#endif
#else
  Buffer=AllocateAlignedPages(1,4096);
  if(Buffer==NULL)Pad2Stop(L"Read buffer",EFI_OUT_OF_RESOURCES);
  for(I=0;I<Count;++I) {
    EFI_BLOCK_IO_PROTOCOL *Io=NULL;
    UINT32 Media;
    UINT64 Last;
    Status=gBS->HandleProtocol(Handles[I],&BlockGuid,(VOID **)&Io);
    if(EFI_ERROR(Status))Pad2Stop(L"Read handle",Status);
    Media=Io->Media->MediaId;Last=Io->Media->LastBlock;
    SetMem(Buffer,4096,0);
    Pad2Trace(0xD5,I);
    Status=Io->ReadBlocks(Io,Media,1,4096,Buffer);
    if(EFI_ERROR(Status))Pad2Stop(L"Read LBA 1",Status);
    if(!Io->Media->ReadOnly || !Io->Media->MediaPresent ||
       Io->Media->MediaId!=Media || Io->Media->BlockSize!=4096 ||
       Io->Media->LastBlock!=Last)Pad2Stop(L"Media changed during read",EFI_MEDIA_CHANGED);
    ++Reads;
    UnicodeSPrint(Text,sizeof(Text),L"Device %u: %lu blocks; GPT header %s\r\n",
      (UINT32)I,Last+1,CompareMem(Buffer,"EFI PART",8)==0?L"present":L"absent");
    Pad2Message(Text);
  }
  FreeAlignedPages(Buffer,1);FreePool(Handles);
  Pad2Trace(0xD6,Reads);
  Pad2Message(L"READ TEST COMPLETE\r\nNo OS handoff. Please photograph the result.\r\nPhysical reset required.\r\n");
  CpuDeadLoop();
#endif
}

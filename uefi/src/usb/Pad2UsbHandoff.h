#ifndef PAD2_USB_HANDOFF_H
#define PAD2_USB_HANDOFF_H
/* Keep USB available throughout arbitrary EFI child loading. Cleanup needs
 * ordinary Boot Services (native PIL creates/looks up locks), so run it before
 * the FIRST actual ExitBootServices attempt, at application TPL. Never do this
 * in an ExitBootServices event after the caller's memory map has been accepted.
 * The first intercepted call returns INVALID_PARAMETER without calling core
 * ExitBootServices. The child must refresh its memory map and retry as specified
 * by the standard EFI exit contract. USB cannot be restarted in this boot.
 * Enabled only in the RAM candidate; native cleanup awaits tablet qualification. */
typedef EFI_STATUS (EFIAPI *PAD2_USB_CLEANUP)(VOID *);
STATIC EFI_EXIT_BOOT_SERVICES mPad2UsbOriginalExit;
STATIC PAD2_USB_CLEANUP mPad2UsbCleanup;
STATIC VOID *mPad2UsbCleanupContext;
STATIC BOOLEAN mPad2UsbExitArmed,mPad2UsbCleaning;
STATIC EFI_STATUS EFIAPI Pad2UsbExit(EFI_HANDLE Image,UINTN Key);
STATIC EFI_STATUS Pad2UsbTableCrc(VOID) {
 UINT32 Crc=0;gBS->Hdr.CRC32=0;
 EFI_STATUS S=gBS->CalculateCrc32(gBS,gBS->Hdr.HeaderSize,&Crc);
 if(!EFI_ERROR(S))gBS->Hdr.CRC32=Crc;
 return S;
}
STATIC VOID Pad2UsbDisarm(VOID) {
 if(!mPad2UsbExitArmed)return;
 if(gBS->ExitBootServices!=Pad2UsbExit||!mPad2UsbOriginalExit)
  Pad2Stop(L"USB exit service changed",EFI_COMPROMISED_DATA);
 gBS->ExitBootServices=mPad2UsbOriginalExit;
 EFI_STATUS S=Pad2UsbTableCrc();
 if(EFI_ERROR(S))Pad2Stop(L"Restore boot service checksum",S);
 mPad2UsbExitArmed=FALSE;
}
STATIC VOID Pad2UsbCleanAndDisarm(VOID) {
 if(mPad2UsbCleaning)Pad2Stop(L"Recursive USB cleanup",EFI_ACCESS_DENIED);
 mPad2UsbCleaning=TRUE;
 EFI_STATUS S=mPad2UsbCleanup(mPad2UsbCleanupContext);
 if(S!=EFI_SUCCESS)Pad2Stop(L"USB firmware cleanup; reset required",S);
 Pad2UsbDisarm();mPad2UsbCleaning=FALSE;
}
STATIC EFI_STATUS EFIAPI Pad2UsbExit(EFI_HANDLE Image,UINTN Key) {
 (VOID)Image;(VOID)Key;
 if(!mPad2UsbExitArmed||!mPad2UsbCleanup)Pad2Stop(L"USB exit state",EFI_COMPROMISED_DATA);
 Pad2UsbCleanAndDisarm();
 /* Core has NOT been called: no exit notifications/partial shutdown occurred.
  * Restored service handles the child's next call with a fresh memory map. */
 return EFI_INVALID_PARAMETER;
}
STATIC EFI_STATUS Pad2UsbArmHandoff(PAD2_USB_CLEANUP Cleanup,VOID *Context) {
 if(mPad2UsbExitArmed||mPad2UsbCleaning)return EFI_ALREADY_STARTED;
 if(!Cleanup||!gBS||!gBS->ExitBootServices||gBS->ExitBootServices==Pad2UsbExit||
    !gBS->CalculateCrc32||gBS->Hdr.HeaderSize!=sizeof(EFI_BOOT_SERVICES))return EFI_UNSUPPORTED;
 mPad2UsbOriginalExit=gBS->ExitBootServices;mPad2UsbCleanup=Cleanup;mPad2UsbCleanupContext=Context;
 UINT32 OldCrc=gBS->Hdr.CRC32;gBS->ExitBootServices=Pad2UsbExit;
 EFI_STATUS S=Pad2UsbTableCrc();
 if(EFI_ERROR(S)){gBS->ExitBootServices=mPad2UsbOriginalExit;gBS->Hdr.CRC32=OldCrc;return S;}
 mPad2UsbExitArmed=TRUE;return EFI_SUCCESS;
}
/* Explicitly end an active session while Boot Services are live. Returning USB
 * applications keep their session for repeat launch/rescan; power actions call
 * this helper before reset. A failed exit attempt may already have disarmed it. */
STATIC VOID Pad2UsbChildReturned(VOID) {
 if(mPad2UsbExitArmed)Pad2UsbCleanAndDisarm();
}
#endif

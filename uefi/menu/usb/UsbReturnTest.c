/* Standard ARM64 removable-media fallback. No storage writes or variables. */
#include <Uefi.h>
EFI_STATUS EFIAPI EfiMain(EFI_HANDLE Image,EFI_SYSTEM_TABLE *System){
 (VOID)Image;
 System->ConOut->ClearScreen(System->ConOut);
 System->ConOut->SetCursorPosition(System->ConOut,0,0);
 System->ConOut->OutputString(System->ConOut,L"USB EFI APPLICATION STARTED\r\n\r\nThis application was loaded from the USB drive.\r\nReturning to the boot menu in ten seconds.\r\n");
 System->BootServices->Stall(10000000);
 return EFI_SUCCESS;
}

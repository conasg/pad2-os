#include <Uefi.h>
EFI_STATUS EFIAPI EfiMain(EFI_HANDLE image,EFI_SYSTEM_TABLE *system) {
  (void)image;
  system->ConOut->OutputString(system->ConOut,L"PAD2 INTENTIONAL CHILD FAILURE\r\n");
  return EFI_ABORTED;
}

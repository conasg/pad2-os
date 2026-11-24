/* Standard EFI application: validates ordinary optional UTF-16 load options,
 * shows success, returns. No filesystem, variable, disk or OS writes. */
#include <Uefi.h>
#include <Protocol/LoadedImage.h>
EFI_STATUS EFIAPI EfiMain(EFI_HANDLE Image,EFI_SYSTEM_TABLE *System) {
  static EFI_GUID Guid=EFI_LOADED_IMAGE_PROTOCOL_GUID;EFI_LOADED_IMAGE_PROTOCOL *Loaded=NULL;
  static CONST CHAR16 Expected[]=L"PAD2-MANAGED-PROBE";
  EFI_STATUS Status=System->BootServices->HandleProtocol(Image,&Guid,(VOID **)&Loaded);
  if(EFI_ERROR(Status))return Status;
  if(!Loaded || !Loaded->DeviceHandle || !Loaded->FilePath || !Loaded->LoadOptions ||
     Loaded->LoadOptionsSize!=sizeof(Expected))return EFI_INVALID_PARAMETER;
  CONST UINT8 *A=Loaded->LoadOptions,*B=(CONST UINT8 *)Expected;
  for(UINTN I=0;I<sizeof(Expected);++I)if(A[I]!=B[I])return EFI_COMPROMISED_DATA;
  System->ConOut->ClearScreen(System->ConOut);
  System->ConOut->SetCursorPosition(System->ConOut,0,10);
  System->ConOut->OutputString(System->ConOut,L"Saved UEFI entry launched successfully.\r\nReturning to the boot menu.\r\n");
  System->BootServices->Stall(2000000);
  return EFI_SUCCESS;
}

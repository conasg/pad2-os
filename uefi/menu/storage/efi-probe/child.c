#include <Uefi.h>
#include <Protocol/LoadedImage.h>
#include <Guid/GlobalVariable.h>
EFI_STATUS EFIAPI EfiMain(EFI_HANDLE image,EFI_SYSTEM_TABLE *system) {
  EFI_GUID guid=EFI_LOADED_IMAGE_PROTOCOL_GUID;
  EFI_LOADED_IMAGE_PROTOCOL *loaded=NULL;
  EFI_STATUS status=system->BootServices->HandleProtocol(image,&guid,(VOID **)&loaded);
  if (EFI_ERROR(status) || !loaded || loaded->LoadOptionsSize!=4 ||
      !loaded->LoadOptions || *(UINT32 *)loaded->LoadOptions!=0x12345678) {
    system->ConOut->OutputString(system->ConOut,L"PAD2 CHILD OPTIONS FAILED\r\n");
    return EFI_INVALID_PARAMETER;
  }
  EFI_GUID global=EFI_GLOBAL_VARIABLE;UINT16 current=0;UINTN bytes=sizeof(current);
  status=system->RuntimeServices->GetVariable(L"BootCurrent",&global,NULL,&bytes,&current);
  if(EFI_ERROR(status) || bytes!=2 || current!=7)return EFI_ABORTED;
  system->ConOut->OutputString(system->ConOut,L"PAD2 CHILD BOOTCURRENT PASS\r\n");
  system->ConOut->OutputString(system->ConOut,L"PAD2 CHILD OPTIONS PASS\r\n");
  return EFI_SUCCESS;
}

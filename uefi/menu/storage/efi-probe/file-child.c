/* Harmless returning EFI application. No storage/variable writes or OS handoff. */
#include <Uefi.h>
#include <Protocol/LoadedImage.h>
#include "../Pad2FileProbeContract.h"
EFI_STATUS EFIAPI EfiMain(EFI_HANDLE Image, EFI_SYSTEM_TABLE *System) {
  EFI_GUID Guid=EFI_LOADED_IMAGE_PROTOCOL_GUID;
  EFI_LOADED_IMAGE_PROTOCOL *Loaded=NULL;
  EFI_STATUS Status=System->BootServices->HandleProtocol(Image,&Guid,(VOID **)&Loaded);
  if(EFI_ERROR(Status) || Loaded==NULL || Loaded->LoadOptions==NULL ||
     Loaded->LoadOptionsSize!=sizeof(PAD2_FILE_PROBE_CONTEXT))return EFI_INVALID_PARAMETER;
  PAD2_FILE_PROBE_CONTEXT *Context=Loaded->LoadOptions;
  if(Context->Magic!=PAD2_FILE_PROBE_MAGIC || Context->Device!=Loaded->DeviceHandle ||
     Loaded->FilePath==NULL || Context->Returned!=0)return EFI_COMPROMISED_DATA;
  System->ConOut->OutputString(System->ConOut,L"EFI application ran from the ESP.\r\n");
  Context->Returned=PAD2_FILE_PROBE_MAGIC;
  return EFI_SUCCESS;
}

/* Existing USB filesystems only. Host activation is a separate guarded phase.
 * Paths copied per scan; every launch uses UEFI LoadImage verification. */
#define PAD2_USB_MENU_AUDIT 1
#define EfiMain Pad2UsbAuditMain
#include "UsbBootAudit.c"
#undef EfiMain
#ifdef PAD2_USB_HOST
#include "Pad2UsbHost.h"
#endif
#include <Protocol/LoadedImage.h>
#include <Guid/FileSystemVolumeLabelInfo.h>
#define PAD2_USB_MAX 8
STATIC VOID *mPad2UsbPaths[PAD2_USB_MAX];
STATIC UINTN mPad2UsbCount;
STATIC CHAR8 mPad2UsbNames[PAD2_USB_MAX][32]; /* FAT volume label, or empty */
STATIC EFI_STATUS mPad2UsbScanStatus;
STATIC int Pad2UsbHandle(EFI_HANDLE Handle) {
 EFI_DEVICE_PATH_PROTOCOL *P=DevicePathFromHandle(Handle);
 if(!P||!IsDevicePathValid(P,4096))return -1;
 UINTN N=GetDevicePathSize(P);return N<=4096?Pad2UsbPath((CONST UINT8 *)P,(unsigned)N):-1;
}
typedef enum { Pad2UsbScanClean, Pad2UsbScanPartial, Pad2UsbScanFailed } PAD2_USB_SCAN_RESULT;
STATIC PAD2_USB_SCAN_RESULT Pad2UsbScan(VOID) {
 for(UINTN I=0;I<mPad2UsbCount;++I)FreePool(mPad2UsbPaths[I]);
 mPad2UsbCount=0;
 EFI_GUID Guid=EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
 EFI_HANDLE *Handles=NULL;UINTN Count=0;
 mPad2UsbScanStatus=gBS->LocateHandleBuffer(ByProtocol,&Guid,NULL,&Count,&Handles);
 if(mPad2UsbScanStatus==EFI_NOT_FOUND){mPad2UsbScanStatus=EFI_SUCCESS;return Pad2UsbScanClean;}
 if(EFI_ERROR(mPad2UsbScanStatus))return Pad2UsbScanFailed;
 for(UINTN I=0;I<Count;++I){
  if(Pad2UsbHandle(Handles[I])!=1)continue;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs=NULL;EFI_FILE_PROTOCOL *Root=NULL,*File=NULL;
  EFI_STATUS S=gBS->HandleProtocol(Handles[I],&Guid,(VOID **)&Fs);
  if(!EFI_ERROR(S)&&Fs)S=Fs->OpenVolume(Fs,&Root);else if(!EFI_ERROR(S))S=EFI_DEVICE_ERROR;
  CHAR8 Name[32];Name[0]=0;
  if(!EFI_ERROR(S)&&Root){
   /* Name for the menu: the volume label, printable ASCII only. Best effort. */
   UINT8 Info[SIZE_OF_EFI_FILE_SYSTEM_VOLUME_LABEL+64];UINTN InfoBytes=sizeof(Info);
   EFI_GUID LabelGuid=EFI_FILE_SYSTEM_VOLUME_LABEL_ID;
   if(!EFI_ERROR(Root->GetInfo(Root,&LabelGuid,&InfoBytes,Info))&&InfoBytes>=2){
    CHAR16 *L=((EFI_FILE_SYSTEM_VOLUME_LABEL *)Info)->VolumeLabel;UINTN N=0,Max=(InfoBytes-2)/2;
    for(UINTN J=0;J<Max&&L[J]&&N<sizeof(Name)-1;++J)Name[N++]=(L[J]>=32&&L[J]<=126)?(CHAR8)L[J]:'?';
    while(N&&Name[N-1]==' ')--N;
    Name[N]=0;
   }
  }
  BOOLEAN Missing=FALSE;
  if(!EFI_ERROR(S)&&Root){
   S=Root->Open(Root,&File,L"\\EFI\\BOOT\\BOOTAA64.EFI",EFI_FILE_MODE_READ,0);
   if(S==EFI_NOT_FOUND){Missing=TRUE;S=EFI_SUCCESS;}
   else if(!EFI_ERROR(S)&&!File)S=EFI_DEVICE_ERROR;
  }else if(!EFI_ERROR(S))S=EFI_DEVICE_ERROR;
  if(File){EFI_STATUS C=File->Close(File);if(!EFI_ERROR(S))S=C;}
  if(Root){EFI_STATUS C=Root->Close(Root);if(!EFI_ERROR(S))S=C;}
  if(EFI_ERROR(S)){mPad2UsbScanStatus=S;continue;}
  if(Missing)continue;
  if(mPad2UsbCount==PAD2_USB_MAX){mPad2UsbScanStatus=EFI_OUT_OF_RESOURCES;break;}
  VOID *Path=FileDevicePath(Handles[I],L"\\EFI\\BOOT\\BOOTAA64.EFI");
  if(!Path){mPad2UsbScanStatus=EFI_OUT_OF_RESOURCES;break;}
  CopyMem(mPad2UsbNames[mPad2UsbCount],Name,sizeof(Name));
  mPad2UsbPaths[mPad2UsbCount++]=Path;
 }
 if(Handles)FreePool(Handles);
 return EFI_ERROR(mPad2UsbScanStatus)?Pad2UsbScanPartial:Pad2UsbScanClean;
}
STATIC EFI_STATUS Pad2UsbLaunch(UINTN Index) {
 if(Index>=mPad2UsbCount)return EFI_INVALID_PARAMETER;
 EFI_HANDLE Child=NULL;
 EFI_STATUS S=gBS->LoadImage(FALSE,gImageHandle,mPad2UsbPaths[Index],NULL,0,&Child);
 if(EFI_ERROR(S))return S;
 EFI_GUID LoadedGuid=EFI_LOADED_IMAGE_PROTOCOL_GUID;
 EFI_LOADED_IMAGE_PROTOCOL *Loaded=NULL;
 S=gBS->HandleProtocol(Child,&LoadedGuid,(VOID **)&Loaded);
 if(EFI_ERROR(S)||!Loaded||Loaded->ImageCodeType!=EfiLoaderCode){gBS->UnloadImage(Child);return EFI_ERROR(S)?S:EFI_UNSUPPORTED;}
 VOID *Base=Loaded->ImageBase;
 S=gBS->StartImage(Child,NULL,NULL);
 /* EFI applications are automatically unloaded when their entry returns.
  * If StartImage rejected the image before entry, clean up only the same
  * still-published image. Never turn a successful return into unload failure. */
 if(EFI_ERROR(S)){
  Loaded=NULL;
  if(!EFI_ERROR(gBS->HandleProtocol(Child,&LoadedGuid,(VOID **)&Loaded))&&Loaded&&Loaded->ImageBase==Base)
   gBS->UnloadImage(Child);
 }
 return S;
}

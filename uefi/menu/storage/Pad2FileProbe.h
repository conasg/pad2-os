/* Qualification only: exact pinned child from one read-only ESP, standard
 * device-path LoadImage/StartImage. Never selects an OS or modifies variables. */
#include <Protocol/LoadedImage.h>
#include <Protocol/DevicePath.h>
#include "Pad2FileProbeContract.h"
#include "Pad2FileProbeImage.h"
STATIC EFI_STATUS Pad2RunFileProbe(EFI_HANDLE Esp) {
  EFI_GUID FsGuid=EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
  EFI_GUID PathGuid=EFI_DEVICE_PATH_PROTOCOL_GUID;
  EFI_GUID LoadedGuid=EFI_LOADED_IMAGE_PROTOCOL_GUID;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs=NULL;
  EFI_FILE_PROTOCOL *Root=NULL,*File=NULL;
  EFI_DEVICE_PATH_PROTOCOL *DevicePath=NULL;
  EFI_LOADED_IMAGE_PROTOCOL *Loaded=NULL;
  EFI_HANDLE Child=NULL;
  VOID *Buffer=NULL,*Path=NULL;
  UINTN Bytes=sizeof(Pad2FileProbeImage)+1,Offset=0;
  CHAR16 Name[]=L"\\EFI\\PAD2\\PROBE.EFI";
  EFI_STATUS Status=gBS->HandleProtocol(Esp,&FsGuid,(VOID **)&Fs);
  if(EFI_ERROR(Status))return Status;
  Status=Fs->OpenVolume(Fs,&Root);
  if(EFI_ERROR(Status))return Status;
  Status=Root->Open(Root,&File,Name,EFI_FILE_MODE_READ,0);
  if(EFI_ERROR(Status))goto Done;
  Status=gBS->AllocatePool(EfiBootServicesData,Bytes,&Buffer);
  if(EFI_ERROR(Status))goto Done;
  Status=File->Read(File,&Bytes,Buffer);
  if(EFI_ERROR(Status))goto Done;
  if(Bytes!=sizeof(Pad2FileProbeImage) || CompareMem(Buffer,Pad2FileProbeImage,Bytes)!=0) {
    Status=EFI_SECURITY_VIOLATION;goto Done;
  }
  Status=gBS->HandleProtocol(Esp,&PathGuid,(VOID **)&DevicePath);
  if(EFI_ERROR(Status))goto Done;
  /* Bound node traversal and require a single complete device path. */
  for(;;) {
    UINT8 *Node=(UINT8 *)DevicePath+Offset;
    UINTN Length=Node[2]+((UINTN)Node[3]<<8);
    if(Length<4 || Offset>4092 || Length>4096-Offset) {Status=EFI_COMPROMISED_DATA;goto Done;}
    if(Node[0]==0x7f) {
      if(Node[1]!=0xff || Length!=4) {Status=EFI_COMPROMISED_DATA;goto Done;}
      break;
    }
    Offset+=Length;
    if(Offset>4092) {Status=EFI_COMPROMISED_DATA;goto Done;}
  }
  Status=gBS->AllocatePool(EfiBootServicesData,Offset+4+sizeof(Name)+4,&Path);
  if(EFI_ERROR(Status))goto Done;
  CopyMem(Path,DevicePath,Offset);
  UINT8 *Node=(UINT8 *)Path+Offset;
  UINTN Length=4+sizeof(Name);
  Node[0]=4;Node[1]=4;Node[2]=(UINT8)Length;Node[3]=(UINT8)(Length>>8);
  CopyMem(Node+4,Name,sizeof(Name));
  Node+=Length;Node[0]=0x7f;Node[1]=0xff;Node[2]=4;Node[3]=0;
  /* NULL source buffer deliberately exercises actual filesystem loading. */
  Status=gBS->LoadImage(FALSE,gImageHandle,Path,NULL,0,&Child);
  if(EFI_ERROR(Status)) {if(Child)gBS->UnloadImage(Child);goto Done;}
  Status=gBS->HandleProtocol(Child,&LoadedGuid,(VOID **)&Loaded);
  if(EFI_ERROR(Status) || Loaded==NULL || Loaded->DeviceHandle!=Esp) {
    gBS->UnloadImage(Child);Status=EFI_COMPROMISED_DATA;goto Done;
  }
  PAD2_FILE_PROBE_CONTEXT Context={PAD2_FILE_PROBE_MAGIC,Esp,0};
  Loaded->LoadOptions=&Context;Loaded->LoadOptionsSize=sizeof(Context);
  Status=gBS->StartImage(Child,NULL,NULL);
  /* A returning application is unloaded by StartImage. Do not use Loaded. */
  if(!EFI_ERROR(Status) && Context.Returned!=PAD2_FILE_PROBE_MAGIC)Status=EFI_ABORTED;
Done:
  if(Path)gBS->FreePool(Path);
  if(Buffer)gBS->FreePool(Buffer);
  if(File)File->Close(File);
  if(Root)Root->Close(Root);
  return Status;
}

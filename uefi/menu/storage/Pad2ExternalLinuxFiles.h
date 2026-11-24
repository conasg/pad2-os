/* V3 external-Linux loader. All writes remain disabled in the storage driver.
 * Manifest/hash checks detect corruption; they are not Secure Boot. */
#include <Library/BaseCryptLib.h>
#include "Pad2LinuxManifest.h"
#include "Pad2ReadBoundedFile.h"
STATIC CHAR16 mPad2LinuxKernelName[]=L"\\EFI\\PAD2\\LINUX\\Image.efi";
STATIC VOID Pad2PrepareExternalLinuxFiles(EFI_HANDLE Esp,VOID **Dtb,CHAR16 **Command,
  UINTN *KernelBytes,UINTN *CommandBytes) {
  EFI_GUID Guid=EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs=NULL;
  EFI_FILE_PROTOCOL *Root=NULL;
  VOID *ManifestData=NULL,*Data[4]={NULL,NULL,NULL,NULL};
  CHAR16 *Names[4]={mPad2LinuxKernelName,L"\\EFI\\PAD2\\LINUX\\pad2.dtb",
    L"\\EFI\\PAD2\\LINUX\\initrd.gz",L"\\EFI\\PAD2\\LINUX\\cmdline.utf16"};
  PAD2_LINUX_MANIFEST Manifest;
  UINT8 Digest[32];
  EFI_STATUS Status=gBS->HandleProtocol(Esp,&Guid,(VOID **)&Fs);
  if(EFI_ERROR(Status))Pad2Stop(L"Linux ESP protocol",Status);
  Status=Fs->OpenVolume(Fs,&Root);
  if(EFI_ERROR(Status))Pad2Stop(L"Linux ESP volume",Status);
  Status=Pad2ReadBoundedFile(Root,L"\\EFI\\PAD2\\LINUX\\LINUX.BIN",192,&ManifestData);
  if(EFI_ERROR(Status))Pad2Stop(L"Linux manifest file",Status);
  if(!Pad2LinuxManifestParse(ManifestData,192,&Manifest))
    Pad2Stop(L"Linux manifest format",EFI_COMPROMISED_DATA);
  Pad2Message(L"Reading and checking Linux files from the ESP...\r\n");
  for(UINTN I=0;I<4;++I) {
    Status=Pad2ReadBoundedFile(Root,Names[I],(UINTN)Manifest.Bytes[I],&Data[I]);
    if(EFI_ERROR(Status))Pad2Stop(Names[I],Status);
    if(!Sha256HashAll(Data[I],(UINTN)Manifest.Bytes[I],Digest))
      Pad2Stop(L"Linux SHA256 computation",EFI_DEVICE_ERROR);
    if(CompareMem(Digest,Manifest.Sha256[I],32)!=0)
      Pad2Stop(Names[I],EFI_COMPROMISED_DATA);
  }
  Status=Root->Close(Root);
  if(EFI_ERROR(Status))Pad2Stop(L"Close Linux ESP",Status);
  /* Manifest parsing bounds every buffer before these accesses. */
  if(CompareMem(Data[0],"MZ",2)!=0 || CompareMem((UINT8 *)Data[0]+56,"ARM\x64",4)!=0 ||
     Pad2Be32(Data[1])!=0xd00dfeed || Pad2Be32((UINT8 *)Data[1]+4)!=Manifest.Bytes[1] ||
     Manifest.Bytes[2]<2 || CompareMem(Data[2],"\x1f\x8b",2)!=0)
    Pad2Stop(L"Linux file structure",EFI_COMPROMISED_DATA);
  CHAR16 *Args=Data[3];UINTN Chars=(UINTN)Manifest.Bytes[3]/2;
  if(Args[Chars-1]!=0)Pad2Stop(L"Linux command terminator",EFI_COMPROMISED_DATA);
  for(UINTN I=0;I+1<Chars;++I)
    if(Args[I]==0)Pad2Stop(L"Linux embedded command terminator",EFI_COMPROMISED_DATA);
  *KernelBytes=(UINTN)Manifest.Bytes[0];*CommandBytes=(UINTN)Manifest.Bytes[3];
  *Dtb=Data[1];*Command=Data[3];mPad2InitrdData=Data[2];
  mPad2InitrdBytes=(UINTN)Manifest.Bytes[2];
  gBS->FreePool(Data[0]);gBS->FreePool(ManifestData);
  Pad2Message(L"Linux files checked. Starting the EFI kernel from the ESP.\r\n");
}

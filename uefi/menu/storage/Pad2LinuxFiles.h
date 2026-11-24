#include "Pad2ReadExactFile.h"
STATIC CHAR16 mPad2LinuxKernelName[]=L"\\EFI\\PAD2\\LINUX\\Image.efi";
STATIC VOID Pad2PrepareLinuxFiles(EFI_HANDLE Esp,VOID **Dtb,CHAR16 **Command,
  UINTN KernelBytes,UINTN CommandBytes) {
  EFI_GUID Guid=EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs=NULL;
  EFI_FILE_PROTOCOL *Root=NULL;
  VOID *KernelCheck=NULL,*NewDtb=NULL,*NewInitrd=NULL,*NewCommand=NULL;
  EFI_STATUS Status=gBS->HandleProtocol(Esp,&Guid,(VOID **)&Fs);
  if(EFI_ERROR(Status))Pad2Stop(L"Linux ESP protocol",Status);
  Status=Fs->OpenVolume(Fs,&Root);
  if(EFI_ERROR(Status))Pad2Stop(L"Linux ESP volume",Status);
  Pad2Message(L"Reading and verifying Linux files from the ESP...\r\n");
  Status=Pad2ReadLinuxFile(Root,L"\\EFI\\PAD2\\LINUX\\Image.efi",mPad2Base+mPad2Header->KernelOffset,KernelBytes,&KernelCheck);
  if(EFI_ERROR(Status))Pad2Stop(L"Linux kernel file",Status);
  gBS->FreePool(KernelCheck);
  Status=Pad2ReadLinuxFile(Root,L"\\EFI\\PAD2\\LINUX\\pad2.dtb",*Dtb,(UINTN)mPad2Header->DtbSize,&NewDtb);
  if(EFI_ERROR(Status))Pad2Stop(L"Linux device tree file",Status);
  Status=Pad2ReadLinuxFile(Root,L"\\EFI\\PAD2\\LINUX\\initrd.gz",mPad2InitrdData,mPad2InitrdBytes,&NewInitrd);
  if(EFI_ERROR(Status))Pad2Stop(L"Linux initramfs file",Status);
  Status=Pad2ReadLinuxFile(Root,L"\\EFI\\PAD2\\LINUX\\cmdline.utf16",*Command,CommandBytes,&NewCommand);
  if(EFI_ERROR(Status))Pad2Stop(L"Linux command line file",Status);
  Status=Root->Close(Root);
  if(EFI_ERROR(Status))Pad2Stop(L"Close Linux ESP",Status);
  *Dtb=NewDtb;*Command=NewCommand;mPad2InitrdData=NewInitrd;
  Pad2Message(L"Linux files verified. Starting the EFI kernel from the ESP.\r\n");
}

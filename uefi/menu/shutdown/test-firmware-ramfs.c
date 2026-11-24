/* Execute the production filesystem with host UEFI services and real bundle. */
#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;
VOID *EFIAPI CopyMem(VOID *D,CONST VOID *S,UINTN N){return memcpy(D,S,N);}
VOID *EFIAPI SetMem(VOID *D,UINTN N,UINT8 V){return memset(D,V,N);}
INTN EFIAPI CompareMem(CONST VOID *A,CONST VOID *B,UINTN N){return memcmp(A,B,N);}
#include "Pad2FirmwareSourceData.h"
#include "Pad2FirmwareRamFs.h"
static EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs;
static EFI_BLOCK_IO_PROTOCOL *Io;
static EFI_STATUS EFIAPI install(EFI_HANDLE *Handle,...){
 va_list A;va_start(A,Handle);unsigned Count=0;
 EFI_GUID FsGuid=EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID,BlockGuid=EFI_BLOCK_IO_PROTOCOL_GUID;
 for(;;){EFI_GUID *G=va_arg(A,EFI_GUID *);if(!G)break;VOID *P=va_arg(A,VOID *);
  if(!memcmp(G,&FsGuid,16))Fs=P;if(!memcmp(G,&BlockGuid,16))Io=P;++Count;}
 va_end(A);assert(Count==4);*Handle=(VOID *)1;return EFI_SUCCESS;
}
static void name(CHAR16 *Out,const char *S){while(*S)*Out++=(unsigned char)*S++;*Out=0;}
int main(int argc,char **argv){
 assert(argc==2);FILE *F=fopen(argv[1],"rb");assert(F);UINT8 *Bytes=malloc(PAD2_FIRMWARE_SOURCE_BYTES);assert(Bytes);
 assert(fread(Bytes,1,PAD2_FIRMWARE_SOURCE_BYTES,F)==PAD2_FIRMWARE_SOURCE_BYTES);fclose(F);
 Boot.InstallMultipleProtocolInterfaces=install;
 assert(Pad2FwInstall(Bytes)==EFI_SUCCESS);assert(Pad2FwInstall(Bytes)==EFI_ALREADY_STARTED);
 assert(Fs&&Io&&Io->Media->ReadOnly&&Io->Media->LogicalPartition);
 assert(Io->ReadBlocks(Io,0,0,0,NULL)==EFI_UNSUPPORTED);
 assert(Io->WriteBlocks(Io,0,0,0,NULL)==EFI_WRITE_PROTECTED);
 EFI_FILE_PROTOCOL *Root,*File;assert(Fs->OpenVolume(Fs,&Root)==EFI_SUCCESS);
 for(UINTN I=0;I<ARRAY_SIZE(mPad2FirmwareFiles);++I){
  const PAD2_FW_FILE *R=&mPad2FirmwareFiles[I];char Ascii[80];CHAR16 Path[80];
  snprintf(Ascii,sizeof(Ascii),"\\IMAGE\\%s",R->Name);name(Path,Ascii);
  assert(Root->Open(Root,&File,Path,EFI_FILE_MODE_READ,0)==EFI_SUCCESS);
  assert(File->Write(File,NULL,NULL)==EFI_WRITE_PROTECTED);
  assert(File->SetInfo(File,NULL,0,NULL)==EFI_WRITE_PROTECTED);
  EFI_GUID G=EFI_FILE_INFO_ID;UINTN N=0;
  assert(File->GetInfo(File,&G,&N,NULL)==EFI_BUFFER_TOO_SMALL);
  EFI_FILE_INFO *Info=malloc(N);assert(Info);
  assert(File->GetInfo(File,&G,&N,Info)==EFI_SUCCESS&&Info->FileSize==R->Bytes);
  free(Info);UINT8 B[4096];UINTN Done=0;
  while(Done<R->Bytes){N=sizeof(B);assert(File->Read(File,&N,B)==EFI_SUCCESS&&N);
   assert(N<=R->Bytes-Done&&!memcmp(B,Bytes+R->Offset+Done,N));Done+=N;}
  N=1;assert(File->Read(File,&N,B)==EFI_SUCCESS&&N==0);
  assert(File->SetPosition(File,MAX_UINT64)==EFI_SUCCESS);UINT64 Pos=0;
  assert(File->GetPosition(File,&Pos)==EFI_SUCCESS&&Pos==R->Bytes);
  assert(File->SetPosition(File,MAX_UINT64-1)==EFI_SUCCESS);N=1;
  assert(File->Read(File,&N,B)==EFI_SUCCESS&&N==0);
  assert(File->SetPosition(File,0)==EFI_SUCCESS);N=1;
  assert(File->Read(File,&N,B)==EFI_SUCCESS&&N==1&&B[0]==Bytes[R->Offset]);
  assert(File->Close(File)==EFI_SUCCESS);assert(File->Close(File)==EFI_INVALID_PARAMETER);
 }
 const char *Bad[]={"","\\","image","image\\","image\\..\\adsp.mdt","image\\missing","other\\adsp.mdt","image\\adsp.mdt\\x"};
 for(unsigned I=0;I<ARRAY_SIZE(Bad);++I){CHAR16 P[80];name(P,Bad[I]);File=(VOID *)1;
  assert(Root->Open(Root,&File,P,EFI_FILE_MODE_READ,0)==EFI_NOT_FOUND&&File==NULL);}
 CHAR16 Valid[80];name(Valid,"image\\adsp.mdt");
 assert(Root->Open(Root,&File,Valid,EFI_FILE_MODE_READ|EFI_FILE_MODE_WRITE,0)==EFI_WRITE_PROTECTED);
 EFI_FILE_PROTOCOL *Held[8];
 for(unsigned I=0;I<7;++I)assert(Fs->OpenVolume(Fs,&Held[I])==EFI_SUCCESS);
 assert(Fs->OpenVolume(Fs,&Held[7])==EFI_OUT_OF_RESOURCES);
 for(unsigned I=0;I<7;++I)assert(Held[I]->Close(Held[I])==EFI_SUCCESS);
 assert(Root->Close(Root)==EFI_SUCCESS);
 assert(Fs->OpenVolume(Fs,&Root)==EFI_SUCCESS);
 assert(Root->Open(Root,&File,Valid,EFI_FILE_MODE_READ,0)==EFI_SUCCESS);
 assert(File->Delete(File)==EFI_WARN_DELETE_FAILURE);assert(Root->Close(Root)==EFI_SUCCESS);
 free(Bytes);puts("PASS:60 files, partial reads, EOF, seeking, info, denied writes/path traversal, pool exhaustion and reuse");return 0;
}

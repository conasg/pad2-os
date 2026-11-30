#ifndef PAD2_FIRMWARE_RAM_FS_H
#define PAD2_FIRMWARE_RAM_FS_H
/* Read-only, manifest-backed filesystem. No backing device, DMA or disk writes.
 * Installed only in a terminal diagnostic; objects remain live until reset. */
#include <Protocol/BlockIo.h>
#include <Protocol/DevicePath.h>
#include <Protocol/SimpleFileSystem.h>
#include <Guid/FileInfo.h>

typedef struct {
 EFI_FILE_PROTOCOL Protocol;
 CONST PAD2_FW_FILE *File;
 UINT64 Position;
 BOOLEAN Used;
} PAD2_FW_OPEN;
STATIC PAD2_FW_OPEN mPad2FwOpen[8];
STATIC CONST UINT8 *mPad2FwBytes;
STATIC UINT64 mPad2FwReadBytes;
STATIC UINTN mPad2FwFileOpens;
STATIC CONST CHAR8 *mPad2FwLastFile;
STATIC EFI_HANDLE mPad2FwHandle;
STATIC EFI_GUID mPad2FwGuid={0x243b3077,0x39a6,0x4f5c,{0x9a,0x73,0x12,0x59,0x9e,0x78,0x36,0x21}};
STATIC PAD2_FW_OPEN *Pad2FwObject(EFI_FILE_PROTOCOL *P) {
 for(UINTN I=0;I<ARRAY_SIZE(mPad2FwOpen);++I)
  if(P==&mPad2FwOpen[I].Protocol && mPad2FwOpen[I].Used)return &mPad2FwOpen[I];
 return NULL;
}
STATIC EFI_STATUS EFIAPI Pad2FwClose(EFI_FILE_PROTOCOL *P) {
 PAD2_FW_OPEN *F=Pad2FwObject(P);if(!F)return EFI_INVALID_PARAMETER;
 F->Used=FALSE;return EFI_SUCCESS;
}
STATIC EFI_STATUS EFIAPI Pad2FwDelete(EFI_FILE_PROTOCOL *P) {
 EFI_STATUS S=Pad2FwClose(P);return EFI_ERROR(S)?S:EFI_WARN_DELETE_FAILURE;
}
STATIC EFI_STATUS EFIAPI Pad2FwWrite(EFI_FILE_PROTOCOL *P,UINTN *N,VOID *B) {
 (VOID)P;(VOID)N;(VOID)B;return EFI_WRITE_PROTECTED;
}
STATIC EFI_STATUS EFIAPI Pad2FwSetInfo(EFI_FILE_PROTOCOL *P,EFI_GUID *G,UINTN N,VOID *B) {
 (VOID)P;(VOID)G;(VOID)N;(VOID)B;return EFI_WRITE_PROTECTED;
}
STATIC EFI_STATUS EFIAPI Pad2FwFlush(EFI_FILE_PROTOCOL *P) {
 return Pad2FwObject(P)?EFI_SUCCESS:EFI_INVALID_PARAMETER;
}
STATIC EFI_STATUS EFIAPI Pad2FwRead(EFI_FILE_PROTOCOL *P,UINTN *N,VOID *B) {
 PAD2_FW_OPEN *F=Pad2FwObject(P);
 if(!F||!N||(!B&&*N))return EFI_INVALID_PARAMETER;
 if(!F->File)return EFI_UNSUPPORTED; /* directory enumeration not needed by PIL */
 UINT64 Left=F->Position<F->File->Bytes?F->File->Bytes-F->Position:0;
 if(*N>Left)*N=(UINTN)Left;
 if(*N)CopyMem(B,mPad2FwBytes+F->File->Offset+(UINTN)F->Position,*N);
 F->Position+=*N;mPad2FwReadBytes+=*N;return EFI_SUCCESS;
}
STATIC EFI_STATUS EFIAPI Pad2FwGetPosition(EFI_FILE_PROTOCOL *P,UINT64 *Pos) {
 PAD2_FW_OPEN *F=Pad2FwObject(P);if(!F||!Pos)return EFI_INVALID_PARAMETER;
 if(!F->File)return EFI_UNSUPPORTED;*Pos=F->Position;return EFI_SUCCESS;
}
STATIC EFI_STATUS EFIAPI Pad2FwSetPosition(EFI_FILE_PROTOCOL *P,UINT64 Pos) {
 PAD2_FW_OPEN *F=Pad2FwObject(P);if(!F)return EFI_INVALID_PARAMETER;
 if(!F->File)return Pos?EFI_UNSUPPORTED:EFI_SUCCESS;
 F->Position=Pos==MAX_UINT64?F->File->Bytes:Pos;return EFI_SUCCESS;
}
STATIC EFI_STATUS EFIAPI Pad2FwGetInfo(EFI_FILE_PROTOCOL *P,EFI_GUID *G,UINTN *N,VOID *B) {
 EFI_GUID FileInfo=EFI_FILE_INFO_ID;PAD2_FW_OPEN *F=Pad2FwObject(P);
 if(!F||!G||!N)return EFI_INVALID_PARAMETER;
 if(CompareMem(G,&FileInfo,sizeof(FileInfo)))return EFI_UNSUPPORTED;
 CONST CHAR8 *Name=F->File?F->File->Name:"";UINTN Len=0;
 while(Name[Len])++Len;
 UINTN Need=OFFSET_OF(EFI_FILE_INFO,FileName)+(Len+1)*sizeof(CHAR16);
 if(*N<Need){*N=Need;return EFI_BUFFER_TOO_SMALL;}
 if(!B)return EFI_INVALID_PARAMETER;
 SetMem(B,Need,0);EFI_FILE_INFO *Info=B;Info->Size=Need;
 Info->FileSize=Info->PhysicalSize=F->File?F->File->Bytes:0;
 Info->Attribute=EFI_FILE_READ_ONLY|(F->File?0:EFI_FILE_DIRECTORY);
 for(UINTN I=0;I<Len;++I)Info->FileName[I]=(UINT8)Name[I];
 *N=Need;return EFI_SUCCESS;
}
STATIC CHAR16 Pad2FwLower(CHAR16 C){return C>='A'&&C<='Z'?C+('a'-'A'):C;}
STATIC BOOLEAN Pad2FwName(CONST CHAR16 *Name,CONST CHAR8 *Ascii) {
 for(UINTN I=0;I<80;++I){if(Pad2FwLower(Name[I])!=(UINT8)Ascii[I])return FALSE;if(!Ascii[I])return TRUE;}
 return FALSE;
}
STATIC EFI_STATUS Pad2FwNew(CONST PAD2_FW_FILE *File,EFI_FILE_PROTOCOL **Out);
STATIC EFI_STATUS EFIAPI Pad2FwOpenFile(EFI_FILE_PROTOCOL *P,EFI_FILE_PROTOCOL **Out,CHAR16 *Name,UINT64 Mode,UINT64 Attr) {
 PAD2_FW_OPEN *F=Pad2FwObject(P);
 if(!F||!Out||!Name)return EFI_INVALID_PARAMETER;*Out=NULL;
 if(Mode!=EFI_FILE_MODE_READ||Attr)return EFI_WRITE_PROTECTED;
 if(F->File)return EFI_UNSUPPORTED;
 if(*Name=='\\')++Name;
 CONST CHAR8 Prefix[]="image\\";
 for(UINTN I=0;I<sizeof(Prefix)-1;++I)
  if(Pad2FwLower(Name[I])!=Prefix[I])return EFI_NOT_FOUND;
 Name+=sizeof(Prefix)-1;
 for(UINTN I=0;I<ARRAY_SIZE(mPad2FirmwareFiles);++I)
  if(Pad2FwName(Name,mPad2FirmwareFiles[I].Name))return Pad2FwNew(&mPad2FirmwareFiles[I],Out);
 return EFI_NOT_FOUND;
}
STATIC EFI_STATUS Pad2FwNew(CONST PAD2_FW_FILE *File,EFI_FILE_PROTOCOL **Out) {
 if(!Out)return EFI_INVALID_PARAMETER;*Out=NULL;
 for(UINTN I=0;I<ARRAY_SIZE(mPad2FwOpen);++I){PAD2_FW_OPEN *F=&mPad2FwOpen[I];if(F->Used)continue;
  SetMem(F,sizeof(*F),0);F->Used=TRUE;F->File=File;
  F->Protocol.Revision=EFI_FILE_PROTOCOL_REVISION;
  F->Protocol.Open=Pad2FwOpenFile;F->Protocol.Close=Pad2FwClose;F->Protocol.Delete=Pad2FwDelete;
  F->Protocol.Read=Pad2FwRead;F->Protocol.Write=Pad2FwWrite;
  F->Protocol.GetPosition=Pad2FwGetPosition;F->Protocol.SetPosition=Pad2FwSetPosition;
  F->Protocol.GetInfo=Pad2FwGetInfo;F->Protocol.SetInfo=Pad2FwSetInfo;F->Protocol.Flush=Pad2FwFlush;
  if(File){++mPad2FwFileOpens;mPad2FwLastFile=File->Name;}
  *Out=&F->Protocol;return EFI_SUCCESS;
 }return EFI_OUT_OF_RESOURCES;
}
STATIC EFI_STATUS EFIAPI Pad2FwVolume(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *P,EFI_FILE_PROTOCOL **Out) {
 (VOID)P;return Pad2FwNew(NULL,Out);
}
STATIC EFI_STATUS EFIAPI Pad2FwBlockReset(EFI_BLOCK_IO_PROTOCOL *P,BOOLEAN Extended) {
 (VOID)P;(VOID)Extended;return EFI_SUCCESS;
}
STATIC EFI_STATUS EFIAPI Pad2FwBlockRead(EFI_BLOCK_IO_PROTOCOL *P,UINT32 Id,EFI_LBA Lba,UINTN N,VOID *B) {
 (VOID)P;(VOID)Id;(VOID)Lba;(VOID)N;(VOID)B;return EFI_UNSUPPORTED;
}
STATIC EFI_STATUS EFIAPI Pad2FwBlockWrite(EFI_BLOCK_IO_PROTOCOL *P,UINT32 Id,EFI_LBA Lba,UINTN N,VOID *B) {
 (VOID)P;(VOID)Id;(VOID)Lba;(VOID)N;(VOID)B;return EFI_WRITE_PROTECTED;
}
STATIC EFI_STATUS EFIAPI Pad2FwBlockFlush(EFI_BLOCK_IO_PROTOCOL *P){(VOID)P;return EFI_SUCCESS;}
STATIC EFI_STATUS Pad2FwInstall(CONST UINT8 *Bytes) {
 STATIC EFI_SIMPLE_FILE_SYSTEM_PROTOCOL Fs={EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_REVISION,Pad2FwVolume};
 STATIC EFI_BLOCK_IO_MEDIA Media;
 STATIC EFI_BLOCK_IO_PROTOCOL Io;
 #pragma pack(1)
 STATIC struct {VENDOR_DEVICE_PATH Vendor;HARDDRIVE_DEVICE_PATH Hd;EFI_DEVICE_PATH_PROTOCOL End;} Path;
 #pragma pack()
 EFI_GUID BlockGuid=EFI_BLOCK_IO_PROTOCOL_GUID,FsGuid=EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
 EFI_GUID PathGuid=EFI_DEVICE_PATH_PROTOCOL_GUID;
 EFI_GUID TypeGuid={0x6848de61,0xeb61,0x4def,{0x9a,0x8e,0x38,0x17,0xcb,0xeb,0x8f,0x1c}};
 if(mPad2FwHandle||!Bytes)return EFI_ALREADY_STARTED;
 mPad2FwBytes=Bytes;
 Media.MediaId=0x50414432;Media.MediaPresent=TRUE;Media.LogicalPartition=TRUE;Media.ReadOnly=TRUE;
 Media.BlockSize=512;Media.LastBlock=(PAD2_FIRMWARE_SOURCE_BYTES+511)/512-1;
 Io.Revision=EFI_BLOCK_IO_PROTOCOL_REVISION;Io.Media=&Media;Io.Reset=Pad2FwBlockReset;
 Io.ReadBlocks=Pad2FwBlockRead;Io.WriteBlocks=Pad2FwBlockWrite;Io.FlushBlocks=Pad2FwBlockFlush;
 Path.Vendor.Header.Type=HARDWARE_DEVICE_PATH;Path.Vendor.Header.SubType=HW_VENDOR_DP;
 Path.Vendor.Header.Length[0]=sizeof(VENDOR_DEVICE_PATH);Path.Vendor.Guid=mPad2FwGuid;
 Path.Hd.Header.Type=MEDIA_DEVICE_PATH;Path.Hd.Header.SubType=MEDIA_HARDDRIVE_DP;
 Path.Hd.Header.Length[0]=sizeof(HARDDRIVE_DEVICE_PATH);Path.Hd.PartitionNumber=1;
 Path.Hd.PartitionStart=1;Path.Hd.PartitionSize=Media.LastBlock+1;
 CopyMem(Path.Hd.Signature,&mPad2FwGuid,16);Path.Hd.MBRType=2;Path.Hd.SignatureType=2;
 Path.End.Type=END_DEVICE_PATH_TYPE;Path.End.SubType=END_ENTIRE_DEVICE_PATH_SUBTYPE;Path.End.Length[0]=4;
 return gBS->InstallMultipleProtocolInterfaces(&mPad2FwHandle,&BlockGuid,&Io,&PathGuid,&Path,
  &TypeGuid,&mPad2FwGuid,&FsGuid,&Fs,NULL);
}

#endif

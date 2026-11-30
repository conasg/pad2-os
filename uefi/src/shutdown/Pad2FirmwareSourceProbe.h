/* Terminal source qualification. Optional controlled-load variant follows only
 * after every source/config/memory check passes. */
#include "Pad2Sha256.h"
#include "Pad2FirmwareRamFs.h"
STATIC UINT64 Pad2FwLoad64(CONST UINT8 *P){UINT64 V;CopyMem(&V,P,8);return V;}
STATIC UINT32 Pad2FwLoad32(CONST UINT8 *P){UINT32 V;CopyMem(&V,P,4);return V;}
STATIC BOOLEAN Pad2FwUtf16(CONST UINT8 *P,CONST CHAR16 *Expected,UINTN Capacity) {
 for(UINTN I=0;I<Capacity;++I){UINT16 V;CopyMem(&V,P+I*2,2);
  if(Pad2FwLower(V)!=Pad2FwLower(Expected[I]))return FALSE;
  if(!V)return TRUE;
 }return FALSE;
}
STATIC VOID Pad2FwCheckMemory(VOID) {
 UINTN N=0,Key=0,Stride=0;UINT32 Version=0;EFI_MEMORY_DESCRIPTOR *Map=NULL;
 EFI_STATUS S=gBS->GetMemoryMap(&N,Map,&Key,&Stride,&Version);
 if(S!=EFI_BUFFER_TOO_SMALL||Stride<sizeof(*Map)||N>1024*1024)
  Pad2Stop(L"Firmware memory-map sizing",EFI_COMPROMISED_DATA);
 N+=32*Stride;S=gBS->AllocatePool(EfiBootServicesData,N,(VOID **)&Map);
 if(EFI_ERROR(S))Pad2Stop(L"Firmware memory-map buffer",S);
 S=gBS->GetMemoryMap(&N,Map,&Key,&Stride,&Version);
 if(EFI_ERROR(S))Pad2Stop(L"Firmware memory map",S);
 if(Stride<sizeof(*Map)||N%Stride)Pad2Stop(L"Firmware memory-map format",EFI_COMPROMISED_DATA);
 UINT64 Cursor=0x9de80000ULL,End=0xa3180000ULL;
 while(Cursor<End){UINT64 Next=Cursor;
  for(UINTN I=0;I<N;I+=Stride){EFI_MEMORY_DESCRIPTOR *D=(VOID *)((UINT8 *)Map+I);
   if(D->NumberOfPages>(MAX_UINT64-D->PhysicalStart)/4096)
    Pad2Stop(L"Firmware memory-map overflow",EFI_COMPROMISED_DATA);
   UINT64 Limit=D->PhysicalStart+D->NumberOfPages*4096;
   if(D->PhysicalStart<=Cursor&&Cursor<Limit){
    if(D->Type!=EfiReservedMemoryType)Pad2Stop(L"Firmware memory is not reserved",EFI_ACCESS_DENIED);
    Next=Limit<End?Limit:End;
   }
  }
  if(Next==Cursor)Pad2Stop(L"Firmware reserved memory gap",EFI_NOT_FOUND);
  Cursor=Next;
 }
 gBS->FreePool(Map);
 Pad2Message(L"ADSP and device-tree destinations are reserved.\r\n");
}
STATIC VOID Pad2FwCheckConfig(VOID) {
 EFI_GUID Guid={0x1f4f1da3,0x4d8d,0x4894,{0xba,0x2a,0x13,0xd3,0x20,0x7f,0x97,0x39}};
 UINT64 *Pil=NULL;EFI_STATUS S=gBS->LocateProtocol(&Guid,NULL,(VOID **)&Pil);
 if(EFI_ERROR(S)||!Pil||Pil[0]!=0x10005||!Pil[6])Pad2Stop(L"Native firmware configuration interface",EFI_UNSUPPORTED);
 CONST CHAR16 *Names[]={L"FULL_ADSP_DTB",L"FULL_ADSP"};
 CONST CHAR16 *Paths[]={L"\\image\\adsp_dtb",L"\\image\\adsp"};
 UINT64 Starts[]={0x9de80000ULL,0x9df00000ULL},Sizes[]={0x80000ULL,0x5280000ULL};
 UINT32 Ids[]={36,1};UINT8 Config[568];
 for(UINTN I=0;I<2;++I){SetMem(Config,sizeof(Config),0);
  /* Slot 6 is lookup by UTF16 name; slot 5 takes a numeric subsystem ID. */
  S=((EFI_STATUS(EFIAPI *)(CONST CHAR16 *,VOID *))(UINTN)Pil[6])(Names[I],Config);
  if(S!=EFI_SUCCESS)Pad2Stop(L"Read native firmware configuration",S);
  if(Pad2FwLoad32(Config+8)!=2||Pad2FwLoad32(Config+236)!=Ids[I]||
     Pad2FwLoad64(Config+240)!=Starts[I]||Pad2FwLoad64(Config+248)!=Sizes[I]||
     !Pad2FwUtf16(Config+12,Names[I],32)||!Pad2FwUtf16(Config+172,Paths[I],32)||
     !Pad2FwUtf16(Config+372,I?L"FULL_ADSP_DTB":L"",32)||
     !Pad2FwUtf16(Config+436,L"",32))
   Pad2Stop(L"Unexpected native firmware configuration",EFI_COMPROMISED_DATA);
 }
 Pad2Message(L"Native ADSP and device-tree configurations match.\r\n");
}
#ifdef PAD2_FIRMWARE_LOAD_PROBE
#include "Pad2FirmwareLoad.h"
#endif
STATIC VOID Pad2FwSourceProbe(VOID) {
 EFI_STATUS S;EFI_FILE_PROTOCOL *Root=NULL,*File=NULL;EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs=NULL;
 EFI_GUID FsGuid=EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID,TypeGuid={0x6848de61,0xeb61,0x4def,{0x9a,0x8e,0x38,0x17,0xcb,0xeb,0x8f,0x1c}};
 Pad2FwCheckConfig();Pad2FwCheckMemory();
 S=Pad2FwInstall(mPad2Base+PAD2_FIRMWARE_SOURCE_OFFSET);
 if(EFI_ERROR(S))Pad2Stop(L"Install private RAM firmware source",S);
 EFI_GUID *Type=NULL;S=gBS->HandleProtocol(mPad2FwHandle,&TypeGuid,(VOID **)&Type);
 if(EFI_ERROR(S)||!Type||CompareMem(Type,&mPad2FwGuid,16))Pad2Stop(L"Private firmware source identity",EFI_COMPROMISED_DATA);
 S=gBS->HandleProtocol(mPad2FwHandle,&FsGuid,(VOID **)&Fs);
 if(EFI_ERROR(S)||!Fs)Pad2Stop(L"Private firmware filesystem",EFI_NOT_FOUND);
 S=Fs->OpenVolume(Fs,&Root);if(EFI_ERROR(S))Pad2Stop(L"Open private firmware source",S);
 for(UINTN I=0;I<ARRAY_SIZE(mPad2FirmwareFiles);++I){CONST PAD2_FW_FILE *F=&mPad2FirmwareFiles[I];
  CHAR16 Path[80];UnicodeSPrint(Path,sizeof(Path),L"\\image\\%a",F->Name);
  S=Root->Open(Root,&File,Path,EFI_FILE_MODE_READ,0);
  if(EFI_ERROR(S))Pad2Stop(L"Open RAM firmware file",S);
  VOID *Data=NULL;S=gBS->AllocatePool(EfiBootServicesData,F->Bytes,&Data);
  if(EFI_ERROR(S))Pad2Stop(L"RAM firmware read buffer",S);
  UINTN N=F->Bytes;S=File->Read(File,&N,Data);UINT8 Digest[32];
  if(EFI_ERROR(S)||N!=F->Bytes||!Pad2Sha256Hash(Data,N,Digest)||CompareMem(Digest,F->Digest,32))
   Pad2Stop(L"RAM filesystem file verification",EFI_COMPROMISED_DATA);
  gBS->FreePool(Data);S=File->Close(File);if(EFI_ERROR(S))Pad2Stop(L"Close RAM firmware file",S);
 }
 S=Root->Close(Root);if(EFI_ERROR(S))Pad2Stop(L"Close RAM firmware source",S);
 Pad2Message(L"All 60 files verified through the private RAM filesystem.\r\n");
#ifdef PAD2_FIRMWARE_LOAD_PROBE
 Pad2FwControlledLoad();
#endif
#ifdef PAD2_USB_FIRMWARE
 return; /* Explicit USB owner performs checked cleanup before OS handoff. */
#endif
 Pad2Message(L"RAM FIRMWARE SOURCE CHECK COMPLETE\r\nNo firmware started. No PMIC state changed.\r\nPhysical reset required.\r\n");
 for(;;)CpuDeadLoop();
}

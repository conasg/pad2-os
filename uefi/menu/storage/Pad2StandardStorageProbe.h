/* Read-only qualification of the standard EDK2 DiskIo/Partition/FAT stack.
 * GPT guard is independent test instrumentation, not a new partition driver.
 * No creation, repair, variable update, image execution or OS handoff here.
 */
#include <Protocol/PartitionInfo.h>
#include <Protocol/SimpleFileSystem.h>
#ifdef PAD2_FILE_EXECUTION_PROBE
#include "Pad2FileProbe.h"
#endif
#define PAD2_EFI_BUILD 1
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "Pad2Gpt.h"
#pragma GCC diagnostic pop

typedef struct {
  EFI_BLOCK_IO_PROTOCOL *Io;
  UINT32 MediaId;
  UINT64 Last;
  UINT64 LastReadLba;
  EFI_STATUS LastReadStatus;
} PAD2_PROBE_MEDIA;
STATIC BOOLEAN Pad2ProbeSameMedia(PAD2_PROBE_MEDIA *M) {
  EFI_BLOCK_IO_MEDIA *B=M->Io->Media;
  return B!=NULL && B->ReadOnly && B->MediaPresent && !B->LogicalPartition &&
    B->MediaId==M->MediaId && B->LastBlock==M->Last && B->BlockSize==4096;
}
STATIC int Pad2ProbeReadGpt(void *Context,uint64_t Lba,size_t Bytes,uint8_t *Data) {
  PAD2_PROBE_MEDIA *M=Context;
  M->LastReadLba=Lba;M->LastReadStatus=EFI_INVALID_PARAMETER;
  if(!Pad2ProbeSameMedia(M) || Lba>M->Last || Bytes%4096 ||
     Bytes/4096>M->Last-Lba+1 || (UINTN)Data%4096)return -1;
  EFI_STATUS S=M->Io->ReadBlocks(M->Io,M->MediaId,Lba,Bytes,Data);
  M->LastReadStatus=S;
  if(!Pad2ProbeSameMedia(M))M->LastReadStatus=EFI_MEDIA_CHANGED;
  return EFI_ERROR(M->LastReadStatus);
}
/* Called only after both headers passed bounded validation (failure 6).
 * Read each table using its own validated geometry; never repair or continue
 * booting on a mismatch. This distinguishes metadata from slot attributes. */
STATIC VOID Pad2DescribeGptMismatch(PAD2_GPT_IO *Reader,PAD2_GPT_WORK *Work) {
  CONST UINT8 *P=Work->Primary,*B=Work->Backup;CHAR16 Text[192];UINT32 Mask=0;
  if(CompareMem(P+40,B+40,8))Mask|=1;
  if(CompareMem(P+48,B+48,8))Mask|=2;
  if(CompareMem(P+56,B+56,16))Mask|=4;
  if(CompareMem(P+80,B+80,4))Mask|=8;
  if(CompareMem(P+84,B+84,4))Mask|=16;
  if(CompareMem(P+88,B+88,4))Mask|=32;
  UnicodeSPrint(Text,sizeof(Text),L"Header mismatch mask %x; table CRC P=%08x B=%08x\r\n",
    Mask,Pad2Lo32(P+88),Pad2Lo32(B+88));Pad2Message(Text);
  UINT32 PSize=Pad2Lo32(P+80)*Pad2Lo32(P+84),BSize=Pad2Lo32(B+80)*Pad2Lo32(B+84);
  UINTN PN=(PSize+4095U)&~4095U,BN=(BSize+4095U)&~4095U;
  int PR=Reader->Read(Reader->Context,Pad2Gpt64(P+72),PN,Work->Table);
  int BR=Reader->Read(Reader->Context,Pad2Gpt64(B+72),BN,Work->Other);
  if(PR || BR){Pad2Message(L"Mismatch detail table read failed.\r\n");return;}
  UINT32 PC=Pad2BsCrc32(Work->Table,PSize),BC=Pad2BsCrc32(Work->Other,BSize);
  UnicodeSPrint(Text,sizeof(Text),L"Actual table CRC P=%08x B=%08x; valid %u/%u\r\n",
    PC,BC,PC==Pad2Lo32(P+88)?1U:0U,BC==Pad2Lo32(B+88)?1U:0U);Pad2Message(Text);
  if((Mask&24)!=0)return;
  UINT32 Count=Pad2Lo32(P+80),Width=Pad2Lo32(P+84),AttributeOnly=0,Structural=0,Shown=0;
  for(UINT32 I=0;I<Count;++I) {
    CONST UINT8 *A=Work->Table+I*Width,*D=Work->Other+I*Width;
    if(CompareMem(A,D,Width)==0)continue;
    BOOLEAN Only=CompareMem(A,D,48)==0 && CompareMem(A+56,D+56,Width-56)==0;
    if(Only)++AttributeOnly;else ++Structural;
    if(Shown++<3) {
      UnicodeSPrint(Text,sizeof(Text),L"Entry %u attrs P=%016lx B=%016lx; attribute-only %u\r\n",
        I+1,Pad2Gpt64(A+48),Pad2Gpt64(D+48),Only?1U:0U);Pad2Message(Text);
    }
  }
  UnicodeSPrint(Text,sizeof(Text),L"Table differences: attribute-only %u; structural %u\r\n",AttributeOnly,Structural);
  Pad2Message(Text);
}
#ifndef PAD2_STORAGE_RESULT
#define PAD2_STORAGE_RESULT VOID
#endif
STATIC PAD2_STORAGE_RESULT Pad2StandardStorageProbe(EFI_HANDLE *Physical,UINTN Count) {
  EFI_GUID BlockGuid=EFI_BLOCK_IO_PROTOCOL_GUID;
  EFI_GUID PartGuid=EFI_PARTITION_INFO_PROTOCOL_GUID;
  EFI_GUID FsGuid=EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
  EFI_GUID EspGuid={0xc12a7328,0xf81f,0x11d2,{0xba,0x4b,0,0xa0,0xc9,0x3e,0xc9,0x3b}};
  PAD2_GPT_WORK *Work=AllocateAlignedPages(EFI_SIZE_TO_PAGES(sizeof(*Work)),4096);
  PAD2_PROBE_MEDIA Media[8];
  EFI_STATUS Status;
  UINTN I,Tables=0,Entries=0,ExpectedEsp=0,Logical=0,Esps=0,Filesystems=0,Loaders=0;
  EFI_HANDLE *All=NULL;UINTN AllCount=0;
#if defined(PAD2_FILE_EXECUTION_PROBE) || defined(PAD2_LINUX_FILE_BOOT)
  EFI_HANDLE ProbeEsp=NULL;
  EFI_GUID ProbeGuid={0x13583fae,0xa3f9,0x57f3,{0xa9,0x71,0x76,0xd7,0x15,0x4e,0xd8,0xf5}};
#endif
  CHAR16 Text[192];
  if(Work==NULL)Pad2Stop(L"GPT work buffer",EFI_OUT_OF_RESOURCES);
  /* Validate all physical GPT copies before allowing standard drivers to bind.
   * Generic PartitionDxe can attempt repairs; the lower driver rejects writes
   * regardless, and this guard prevents deliberately feeding it damaged GPT. */
  for(I=0;I<Count;++I) {
    PAD2_GPT Gpt;EFI_BLOCK_IO_PROTOCOL *Io=NULL;UINTN Used=0,Esp=0;
    Status=gBS->HandleProtocol(Physical[I],&BlockGuid,(VOID **)&Io);
    if(EFI_ERROR(Status) || Io==NULL || Io->Media==NULL)Pad2Stop(L"GPT media",EFI_DEVICE_ERROR);
    Media[I].Io=Io;Media[I].MediaId=Io->Media->MediaId;Media[I].Last=Io->Media->LastBlock;
    PAD2_GPT_IO Reader={&Media[I],4096,Media[I].Last,Pad2ProbeReadGpt};
    Media[I].LastReadLba=0;Media[I].LastReadStatus=EFI_SUCCESS;
    Pad2Trace(0xC0,I);
    unsigned Failure=0;
    if(!Pad2GptReadDetailed(&Reader,Work,&Gpt,&Failure)) {
      UnicodeSPrint(Text,sizeof(Text),L"GPT failure: device %u, check %u, LBA %lu, read %r\r\n",
        (UINT32)I,(UINT32)Failure,Media[I].LastReadLba,Media[I].LastReadStatus);
      Pad2Message(Text);
      if(Failure==6)Pad2DescribeGptMismatch(&Reader,Work);
      Pad2Stop(L"Primary/backup GPT validation",EFI_COMPROMISED_DATA);
    }
#ifdef PAD2_BOOT_DISK_ONLY
    if(Count!=1 || CompareMem(Gpt.DiskGuid,mPad2BootDiskGuid,16)!=0)
      Pad2Stop(L"Main disk GPT identity",EFI_COMPROMISED_DATA);
#endif
    for(UINTN J=0;J<Gpt.Count;++J) {
      CONST UINT8 *E=Gpt.Entries+J*Gpt.EntryBytes;
      if(!Pad2BsZero(E,16))++Used;
      if(CompareMem(E,&EspGuid,16)==0)++Esp;
    }
    ++Tables;Entries+=Used;ExpectedEsp+=Esp;
    UnicodeSPrint(Text,sizeof(Text),L"Device %u: GPT valid; %u partitions; %u ESPs\r\n",(UINT32)I,(UINT32)Used,(UINT32)Esp);
    Pad2Message(Text);
  }
  FreeAlignedPages(Work,EFI_SIZE_TO_PAGES(sizeof(*Work)));
  Pad2Trace(0xC1,Tables);
  /* StartImage may automatically connect controllers. No standard storage
   * driver may be started until EVERY physical GPT has passed validation. */
  Pad2ActivateStandardStorage();
  for(I=0;I<Count;++I) {
    if(!Pad2ProbeSameMedia(&Media[I]))Pad2Stop(L"Media changed before connect",EFI_MEDIA_CHANGED);
    Pad2Trace(0xC2,I);
    Status=gBS->ConnectController(Physical[I],NULL,NULL,TRUE);
    if(EFI_ERROR(Status) && Status!=EFI_ALREADY_STARTED)Pad2Stop(L"Connect standard disk drivers",Status);
    if(!Pad2ProbeSameMedia(&Media[I]))Pad2Stop(L"Media changed after connect",EFI_MEDIA_CHANGED);
  }
  Pad2Trace(0xC3,Count);
  Status=gBS->LocateHandleBuffer(ByProtocol,&BlockGuid,NULL,&AllCount,&All);
  if(EFI_ERROR(Status) || AllCount>1032)Pad2Stop(L"Enumerate standard partitions",EFI_COMPROMISED_DATA);
  for(I=0;I<AllCount;++I) {
    EFI_BLOCK_IO_PROTOCOL *Io=NULL;EFI_PARTITION_INFO_PROTOCOL *Part=NULL;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs=NULL;EFI_FILE_PROTOCOL *Root=NULL,*File=NULL;
    Status=gBS->HandleProtocol(All[I],&BlockGuid,(VOID **)&Io);
    if(EFI_ERROR(Status) || Io==NULL || Io->Media==NULL || !Io->Media->ReadOnly)
      Pad2Stop(L"Published media not read-only",EFI_ACCESS_DENIED);
    if(!Io->Media->LogicalPartition)continue;
    ++Logical;
    Status=gBS->HandleProtocol(All[I],&PartGuid,(VOID **)&Part);
    if(EFI_ERROR(Status) || Part==NULL || Part->Type!=PARTITION_TYPE_GPT)
      Pad2Stop(L"Standard GPT partition protocol",EFI_COMPROMISED_DATA);
    if(CompareMem(&Part->Info.Gpt.PartitionTypeGUID,&EspGuid,16)!=0)continue;
    ++Esps;Pad2Trace(0xC4,Esps);
    Status=gBS->HandleProtocol(All[I],&FsGuid,(VOID **)&Fs);
    if(Status==EFI_UNSUPPORTED || Status==EFI_NOT_FOUND)continue;
    if(EFI_ERROR(Status) || Fs==NULL)Pad2Stop(L"ESP filesystem protocol",Status);
    Status=Fs->OpenVolume(Fs,&Root);
    if(EFI_ERROR(Status))Pad2Stop(L"Open ESP read-only",Status);
    ++Filesystems;
#if defined(PAD2_FILE_EXECUTION_PROBE) || defined(PAD2_LINUX_FILE_BOOT)
    if(CompareMem(&Part->Info.Gpt.UniquePartitionGUID,&ProbeGuid,16)==0) {
      if(ProbeEsp!=NULL)Pad2Stop(L"Duplicate probe ESP identity",EFI_COMPROMISED_DATA);
      ProbeEsp=All[I];
    }
#endif
    Status=Root->Open(Root,&File,L"\\EFI\\BOOT\\BOOTAA64.EFI",EFI_FILE_MODE_READ,0);
    if(Status==EFI_NOT_FOUND) {Root->Close(Root);continue;}
    if(EFI_ERROR(Status)) {Root->Close(Root);Pad2Stop(L"Open fallback file read-only",Status);}
    UINT8 Header[64];UINTN Bytes=sizeof(Header);
    Status=File->Read(File,&Bytes,Header);File->Close(File);Root->Close(Root);
    if(EFI_ERROR(Status))Pad2Stop(L"Read fallback file",Status);
    if(Bytes==64 && Header[0]=='M' && Header[1]=='Z')++Loaders;
  }
  FreePool(All);
  if(Esps>ExpectedEsp || Logical>Entries)Pad2Stop(L"Unexpected partition counts",EFI_COMPROMISED_DATA);
  UnicodeSPrint(Text,sizeof(Text),L"EDK2: %u partitions; %u/%u ESPs\r\nFAT ESPs: %u; fallback MZ headers: %u\r\n",
    (UINT32)Logical,(UINT32)Esps,(UINT32)ExpectedEsp,(UINT32)Filesystems,(UINT32)Loaders);
  Pad2Message(Text);
#ifdef PAD2_LINUX_FILE_BOOT
  if(ExpectedEsp!=1 || Esps!=1 || Filesystems!=1 || ProbeEsp==NULL || Logical!=Entries)
    Pad2Stop(L"Exact Linux ESP discovery",EFI_COMPROMISED_DATA);
  return ProbeEsp;
#endif
#ifdef PAD2_FILE_EXECUTION_PROBE
  if(ExpectedEsp!=1 || Esps!=1 || Filesystems!=1 || ProbeEsp==NULL || Logical!=Entries)
    Pad2Stop(L"Exact probe ESP discovery",EFI_COMPROMISED_DATA);
  Pad2Trace(0xC7,0);
  Status=Pad2RunFileProbe(ProbeEsp);
  if(EFI_ERROR(Status))Pad2Stop(L"EFI file load/start/return",Status);
  Pad2Message(L"EFI FILE LOAD / START / RETURN PASSED\r\n");
#endif
  Pad2Trace(0xC6,Logical);
  Pad2Message(L"STANDARD STORAGE TEST COMPLETE\r\n");
  if(Filesystems)Pad2Message(L"ESP filesystem opened successfully.\r\n");
  else if(ExpectedEsp==0)Pad2Message(L"No ESP partitions found on this device.\r\n");
  else Pad2Message(L"ESP partition found; no FAT filesystem opened.\r\n");
  Pad2Message(L"No OS handoff. Physical reset required.\r\n");
  for(;;)CpuDeadLoop();
}

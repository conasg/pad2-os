/* Exact probe logic with mocked EFI boundaries and independently encoded GPT. */
#include <Uefi.h>
#include <Protocol/BlockIo.h>
#include <Protocol/PartitionInfo.h>
#include <Protocol/SimpleFileSystem.h>
#include <Library/BaseMemoryLib.h>
#include <stdio.h>
#include <string.h>
#include <setjmp.h>
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;
static EFI_SYSTEM_TABLE System,*gST=&System;
static EFI_HANDLE gImageHandle=(VOID *)99;
static unsigned Loads,Starts,Lookups;
static VOID Pad2CheckDebugReservations(VOID){}
static EFI_BLOCK_IO_PROTOCOL Io[4];
static EFI_BLOCK_IO_MEDIA Media[4];
static EFI_PARTITION_INFO_PROTOCOL Part;
static EFI_SIMPLE_FILE_SYSTEM_PROTOCOL Fs;
static EFI_FILE_PROTOCOL Root,File;
static EFI_HANDLE Handles[4]={(VOID *)1,(VOID *)2,(VOID *)3,(VOID *)4};
static _Alignas(4096) UINT8 Scratch[131072];
static UINT8 Disk[1048576];static size_t DiskBytes;
static unsigned Scenario,Reads,Connects,Opens,Closes,Stage,Fault;
static jmp_buf Done;
VOID *EFIAPI CopyMem(VOID *d,CONST VOID *s,UINTN n){return memcpy(d,s,n);}
VOID *EFIAPI SetMem(VOID *d,UINTN n,UINT8 v){return memset(d,v,n);}
INTN EFIAPI CompareMem(CONST VOID *a,CONST VOID *b,UINTN n){return memcmp(a,b,n);}
static VOID Pad2Trace(UINTN s,UINTN v){Stage=(unsigned)s;(void)v;}
static VOID Pad2Message(CHAR16 *s){(void)s;}
static VOID Pad2Stop(CHAR16 *s,EFI_STATUS v){(void)s;(void)v;longjmp(Done,1);}
static VOID CpuDeadLoop(VOID){longjmp(Done,2);}
static VOID *AllocateAlignedPages(UINTN n,UINTN a){if(n*4096>sizeof(Scratch)||a!=4096)longjmp(Done,3);return Scenario==8?NULL:Scratch;}
static VOID FreeAlignedPages(VOID *p,UINTN n){(void)p;(void)n;}
static VOID FreePool(VOID *p){(void)p;}
static UINTN UnicodeSPrint(CHAR16 *s,UINTN n,CONST CHAR16 *fmt,...){(void)fmt;if(n>=2)*s=0;return 0;}
#define PAD2_STANDARD_STORAGE_PROBE 1
#include "Pad2StorageProbe.h"
#undef memcpy
#undef memset
#undef memcmp
static EFI_STATUS EFIAPI readBlocks(EFI_BLOCK_IO_PROTOCOL *io,UINT32 media,EFI_LBA lba,UINTN n,VOID *buf){
  if(media!=7 || n%4096 || (UINTN)buf%4096 || lba>=DiskBytes/4096 || n>DiskBytes-lba*4096)longjmp(Done,3);
  ++Reads;memcpy(buf,Disk+lba*4096,n);
  if(Scenario==1 && lba==Media[0].LastBlock)((UINT8 *)buf)[16]^=1;
  if(Scenario==6)io->Media->MediaId++;
  return Scenario==7?EFI_DEVICE_ERROR:EFI_SUCCESS;
}
static EFI_STATUS EFIAPI handle(EFI_HANDLE h,EFI_GUID *g,VOID **out){
  EFI_GUID bg=EFI_BLOCK_IO_PROTOCOL_GUID;
  EFI_GUID pg=EFI_PARTITION_INFO_PROTOCOL_GUID;
  EFI_GUID fg=EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
  if(!memcmp(g,&bg,16)){*out=&Io[(UINTN)h-1];return EFI_SUCCESS;}
  if(!memcmp(g,&pg,16)){*out=&Part;return Scenario==4?EFI_UNSUPPORTED:EFI_SUCCESS;}
  if(!memcmp(g,&fg,16)){*out=&Fs;return Scenario==9?EFI_UNSUPPORTED:EFI_SUCCESS;}
  longjmp(Done,3);
}
static EFI_STATUS EFIAPI connect(EFI_HANDLE h,EFI_HANDLE *drivers,EFI_DEVICE_PATH_PROTOCOL *path,BOOLEAN recursive){
  (void)h;if(drivers || path || !recursive || Reads!=8)longjmp(Done,3);
  ++Connects;return Scenario==2?EFI_DEVICE_ERROR:EFI_SUCCESS;
}
static EFI_STATUS EFIAPI watchdog(UINTN a,UINT64 b,UINTN c,CHAR16 *d){(void)a;(void)b;(void)c;(void)d;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI load(BOOLEAN policy,EFI_HANDLE parent,EFI_DEVICE_PATH_PROTOCOL *path,VOID *data,UINTN bytes,EFI_HANDLE *out){
  (void)policy;(void)parent;(void)path;
  CONST VOID *expected[]={Pad2RestrictedDriver,Pad2DiskIoDriver,Pad2PartitionDriver,Pad2FatDriver};
  UINTN sizes[]={sizeof(Pad2RestrictedDriver),sizeof(Pad2DiskIoDriver),sizeof(Pad2PartitionDriver),sizeof(Pad2FatDriver)};
  if(Loads>=4 || data!=expected[Loads] || bytes!=sizes[Loads] || (Loads && Reads!=8))longjmp(Done,3);
  *out=(VOID *)(UINTN)(++Loads+10);
  return Scenario==11 && Loads==3?EFI_LOAD_ERROR:EFI_SUCCESS;
}
static EFI_STATUS EFIAPI start(EFI_HANDLE h,UINTN *n,CHAR16 **s){
  (void)h;(void)n;(void)s;
  /* Model StartImage auto-connection: any consumer starting may immediately
   * read/publish children. Validation MUST already be complete at that point. */
  if(Starts && Reads!=8)longjmp(Done,3);
  ++Starts;return Scenario==12 && Starts==3?EFI_DEVICE_ERROR:EFI_SUCCESS;
}
static EFI_STATUS EFIAPI locate(EFI_LOCATE_SEARCH_TYPE t,EFI_GUID *g,VOID *k,UINTN *n,EFI_HANDLE **out){(void)t;(void)g;(void)k;++Lookups;
  if(Lookups==1)return EFI_NOT_FOUND;
  *n=Starts>=3?4:2;*out=Handles;
  if(Scenario==13 && Lookups==2)*n=10; /* old premature-binding failure */
  if(Scenario==14 && Lookups==2)return EFI_DEVICE_ERROR;
  return EFI_SUCCESS;}
static EFI_STATUS EFIAPI openVolume(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs,EFI_FILE_PROTOCOL **out){(void)fs;*out=&Root;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI openFile(EFI_FILE_PROTOCOL *root,EFI_FILE_PROTOCOL **out,CHAR16 *name,UINT64 mode,UINT64 attrs){
  (void)root;(void)name;if(mode!=EFI_FILE_MODE_READ || attrs)longjmp(Done,3);
  ++Opens;*out=&File;return Scenario==5?EFI_NOT_FOUND:EFI_SUCCESS;
}
static EFI_STATUS EFIAPI closeFile(EFI_FILE_PROTOCOL *f){(void)f;++Closes;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI readFile(EFI_FILE_PROTOCOL *f,UINTN *n,VOID *buf){(void)f;if(*n!=64)longjmp(Done,3);memset(buf,0,*n);memcpy(buf,"MZ",2);return Scenario==10?EFI_DEVICE_ERROR:EFI_SUCCESS;}
int main(int argc,char **argv){
  if(argc!=2)return 10;FILE *f=fopen(argv[1],"rb");if(!f)return 11;
  DiskBytes=fread(Disk,1,sizeof(Disk),f);fclose(f);if(!DiskBytes || DiskBytes%4096)return 12;
  Boot.SetWatchdogTimer=watchdog;Boot.LoadImage=load;Boot.StartImage=start;Boot.HandleProtocol=handle;Boot.LocateHandleBuffer=locate;Boot.ConnectController=connect;
  Fs.OpenVolume=openVolume;Root.Open=openFile;Root.Close=closeFile;File.Close=closeFile;File.Read=readFile;
  Part.Type=PARTITION_TYPE_GPT;EFI_GUID esp={0xc12a7328,0xf81f,0x11d2,{0xba,0x4b,0,0xa0,0xc9,0x3e,0xc9,0x3b}};
  Part.Info.Gpt.PartitionTypeGUID=esp;
  for(Scenario=0;Scenario<15;++Scenario){
    Loads=Starts=Lookups=Reads=Connects=Opens=Closes=Stage=Fault=0;memset(Media,0,sizeof(Media));
    for(unsigned i=0;i<4;++i){Media[i].ReadOnly=1;Media[i].MediaPresent=1;
      Media[i].LogicalPartition=i>=2;Media[i].MediaId=7;Media[i].BlockSize=4096;
      Media[i].LastBlock=DiskBytes/4096-1;Io[i].Media=&Media[i];Io[i].ReadBlocks=readBlocks;}
    if(Scenario==3)Media[2].ReadOnly=0;
    int result=setjmp(Done);if(!result)Pad2StorageProbe();
    int success=Scenario==0 || Scenario==5 || Scenario==9;
    if(result!=(success?2:1)){fprintf(stderr,"scenario %u result %d\n",Scenario,result);return 20;}
    if(success && (Stage!=0xc6 || Connects!=2 || Starts!=4 || Loads!=4))return 21;
    if((Scenario==1 || Scenario==6 || Scenario==7 || Scenario==8) && (Connects || Opens))return 22;
    if(Scenario==0 && (Opens!=2 || Closes!=4))return 23;
    if(Scenario==5 && (Opens!=2 || Closes!=2))return 24;
    if(Scenario==10 && Closes!=2)return 25;
    if((Scenario==1 || Scenario==6 || Scenario==7 || Scenario==8) && (Loads!=1 || Starts!=1))return 26;
    if((Scenario==11 || Scenario==12) && (Connects || Opens))return 27;
    if((Scenario==13 || Scenario==14) && (Reads || Loads!=1 || Starts!=1))return 28;
  }
  puts("PASS: 15 integrated standard-storage cases; deferred driver activation and automatic-connect boundary; mirrored-GPT gate before connect, read-only opens, file closure, media/error stops");
  return 0;
}

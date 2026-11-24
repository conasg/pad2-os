/* Host mocks exercise the exact stop-probe control flow, not hardware. */
#include <Uefi.h>
#include <Protocol/BlockIo.h>
#include <stdio.h>
#include <string.h>
#include <setjmp.h>
#include <stdarg.h>
static EFI_SYSTEM_TABLE System;
static EFI_BOOT_SERVICES Boot;
static EFI_SYSTEM_TABLE *gST=&System;
static EFI_BOOT_SERVICES *gBS=&Boot;
static EFI_HANDLE gImageHandle=(VOID *)99;
static EFI_BLOCK_IO_PROTOCOL Io[2];
static EFI_BLOCK_IO_MEDIA Media[2];
static EFI_HANDLE Handles[2]={(VOID *)1,(VOID *)2};
static _Alignas(4096) UINT8 Buffer[4096];
static unsigned Scenario,Lookups,Loads,Starts,Reads,Stage;
static jmp_buf Done;
static VOID Pad2Message(CHAR16 *s){(void)s;}
static VOID Pad2Trace(UINTN stage,UINTN value){Stage=(unsigned)stage;(void)value;}
static VOID Pad2Stop(CHAR16 *s,EFI_STATUS status){(void)s;(void)status;longjmp(Done,1);}
static VOID CpuDeadLoop(VOID){longjmp(Done,2);}
static VOID Pad2CheckDebugReservations(VOID){}
static VOID *AllocateAlignedPages(UINTN n,UINTN align){(void)n;(void)align;return Scenario==7?NULL:Buffer;}
static VOID FreeAlignedPages(VOID *p,UINTN n){(void)p;(void)n;}
static VOID FreePool(VOID *p){(void)p;}
static VOID SetMem(VOID *p,UINTN n,UINT8 value){memset(p,value,n);}
static INTN CompareMem(CONST VOID *a,CONST VOID *b,UINTN n){return memcmp(a,b,n);}
static UINTN UnicodeSPrint(CHAR16 *out,UINTN n,CONST CHAR16 *format,...){(void)format;if(n>=2)*out=0;return 0;}
#include "Pad2StorageProbe.h"
static EFI_STATUS EFIAPI watchdog(UINTN a,UINT64 b,UINTN c,CHAR16 *d){(void)a;(void)b;(void)c;(void)d;return Scenario==8?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI locate(EFI_LOCATE_SEARCH_TYPE type,EFI_GUID *guid,VOID *key,UINTN *count,EFI_HANDLE **handles){
  (void)type;(void)guid;(void)key;++Lookups;
  if(Lookups==1 && Scenario!=1)return EFI_NOT_FOUND;
  *count=Scenario==9?9:2;*handles=Handles;return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI load(BOOLEAN policy,EFI_HANDLE parent,EFI_DEVICE_PATH_PROTOCOL *path,VOID *data,UINTN n,EFI_HANDLE *child){
  (void)policy;(void)parent;(void)path;(void)data;(void)n;++Loads;*child=(VOID *)4;
  return Scenario==2?EFI_LOAD_ERROR:EFI_SUCCESS;
}
static EFI_STATUS EFIAPI start(EFI_HANDLE child,UINTN *size,CHAR16 **data){(void)child;(void)size;(void)data;++Starts;return Scenario==3?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI handle(EFI_HANDLE h,EFI_GUID *guid,VOID **out){(void)guid;*out=&Io[(UINTN)h-1];return EFI_SUCCESS;}
static EFI_STATUS EFIAPI readBlocks(EFI_BLOCK_IO_PROTOCOL *io,UINT32 media,EFI_LBA lba,UINTN size,VOID *buffer){
  if(media!=7 || lba!=1 || size!=4096 || (UINTN)buffer%4096)longjmp(Done,3);
  ++Reads;memcpy(buffer,"EFI PART",8);
  if(Scenario==6)io->Media->MediaId++;
  return Scenario==5?EFI_DEVICE_ERROR:EFI_SUCCESS;
}
int main(void){
  Boot.SetWatchdogTimer=watchdog;Boot.LocateHandleBuffer=locate;
  Boot.LoadImage=load;Boot.StartImage=start;Boot.HandleProtocol=handle;
  for(Scenario=0;Scenario<10;++Scenario){
    Lookups=Loads=Starts=Reads=Stage=0;
    memset(Media,0,sizeof(Media));memset(Io,0,sizeof(Io));
    for(unsigned i=0;i<2;++i){Media[i].ReadOnly=1;Media[i].MediaPresent=1;
      Media[i].BlockSize=4096;Media[i].IoAlign=4096;Media[i].LastBlock=100;
      Media[i].MediaId=7;Io[i].Media=&Media[i];Io[i].ReadBlocks=readBlocks;}
    if(Scenario==4)Media[1].ReadOnly=0; // Must catch second media BEFORE first read.
    int result=setjmp(Done);
    if(!result)Pad2StorageProbe();
    if(Scenario==0){if(result!=2 || Stage!=0xd6 || Reads!=2 || Starts!=1)return 1;}
    else if(result!=1)return 2;
    if((Scenario==1 || Scenario==8) && (Loads || Starts || Reads))return 3;
    if(Scenario==2 && (Starts || Reads))return 4;
    if((Scenario==3 || Scenario==4 || Scenario==7 || Scenario==9) && Reads)return 5;
    if((Scenario==5 || Scenario==6) && Reads!=1)return 6;
  }
  puts("PASS: 10 stop-probe control-flow cases; read bounds, media guards and no OS continuation");
  return 0;
}

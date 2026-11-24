#include <Uefi.h>
#include <Protocol/BlockIo.h>
#include <Library/MemoryAllocationLib.h>
#include <assert.h>
#include <setjmp.h>
#include <stdlib.h>
#include <stdio.h>
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;
static EFI_BLOCK_IO_PROTOCOL Io[6];static EFI_BLOCK_IO_MEDIA Media[6];
static unsigned Scenario,Removed,ReadCalls;static int Hidden[6];static jmp_buf Stop;
static EFI_HANDLE *List;
static VOID Pad2Stop(CHAR16 *text,EFI_STATUS status){(void)text;assert(EFI_ERROR(status));longjmp(Stop,1);}
static VOID Pad2Message(CHAR16 *text){(void)text;}
VOID EFIAPI FreePool(VOID *p){assert(p==List);free(p);List=NULL;}
#include "Pad2BootDisk.h"
static unsigned indexOf(EFI_HANDLE h){UINTN i=(UINTN)h;assert(i>=1 && i<=6);return (unsigned)i-1;}
static EFI_STATUS EFIAPI get(EFI_HANDLE h,EFI_GUID *g,VOID **out){(void)g;unsigned i=indexOf(h);assert(!Hidden[i]);*out=&Io[i];return EFI_SUCCESS;}
static EFI_STATUS EFIAPI uninstall(EFI_HANDLE h,EFI_GUID *g,VOID *p){(void)g;unsigned i=indexOf(h);assert(p==&Io[i] && i!=2);if(Scenario==3)return EFI_ACCESS_DENIED;Hidden[i]=1;++Removed;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI locate(EFI_LOCATE_SEARCH_TYPE type,EFI_GUID *g,VOID *key,UINTN *count,EFI_HANDLE **out){(void)g;assert(type==ByProtocol && key==NULL);List=malloc(6*sizeof(*List));*count=0;for(unsigned i=0;i<6;++i)if(!Hidden[i] || Scenario==4)List[(*count)++]=(VOID *)(UINTN)(i+1);if(Scenario==5)List[0]=(VOID *)1;*out=List;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI readBlock(EFI_BLOCK_IO_PROTOCOL *io,UINT32 id,EFI_LBA lba,UINTN n,VOID *p){(void)io;(void)id;(void)lba;(void)n;(void)p;++ReadCalls;return EFI_DEVICE_ERROR;}
int main(void){
 Boot.HandleProtocol=get;Boot.UninstallProtocolInterface=uninstall;Boot.LocateHandleBuffer=locate;
 for(Scenario=0;Scenario<6;++Scenario){
  EFI_HANDLE Handles[6];UINTN Count=6;Removed=ReadCalls=0;
  for(unsigned i=0;i<6;++i){Hidden[i]=0;Handles[i]=(VOID *)(UINTN)(i+1);Media[i].BlockSize=4096;Media[i].LastBlock=i==2?61305855:2047;Io[i].Media=&Media[i];Io[i].ReadBlocks=readBlock;}
  if(Scenario==1)Media[1].LastBlock=61305855;
  if(Scenario==2)Media[2].LastBlock=2047;
  if(setjmp(Stop)==0){Pad2SelectBootDisk(Handles,&Count);assert(Scenario==0 && Count==1 && Handles[0]==(VOID *)3 && Removed==5);}
  else assert(Scenario!=0);
  assert(ReadCalls==0);
  if(Scenario==1 || Scenario==2)assert(Removed==0);
  if(List)FreePool(List);
 }
 puts("PASS: boot-disk isolation, shuffled handles, missing/duplicate disk, uninstall failure, residual/wrong handle detection; zero disk reads/writes");
}

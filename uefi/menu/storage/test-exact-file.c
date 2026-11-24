#include <Uefi.h>
#include <Protocol/SimpleFileSystem.h>
#include <Library/BaseMemoryLib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;
static EFI_FILE_PROTOCOL Root,File;
static unsigned Scenario,Closes,Allocs,Frees;
static UINTN Position,Length;
static UINT8 Expected[131073],Content[131074];
INTN EFIAPI CompareMem(CONST VOID *a,CONST VOID *b,UINTN n){return memcmp(a,b,n);}
#include "Pad2ReadExactFile.h"
static EFI_STATUS EFIAPI allocate(EFI_MEMORY_TYPE type,UINTN n,VOID **out) {
  assert(type==EfiBootServicesData);if(Scenario==5)return EFI_OUT_OF_RESOURCES;
  *out=malloc(n);assert(*out);++Allocs;return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI release(VOID *p){assert(p);free(p);++Frees;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI openFile(EFI_FILE_PROTOCOL *r,EFI_FILE_PROTOCOL **f,CHAR16 *name,UINT64 mode,UINT64 attr) {
  assert(r==&Root && name && mode==EFI_FILE_MODE_READ && attr==0);
  if(Scenario==4)return EFI_NOT_FOUND;*f=&File;return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI readFile(EFI_FILE_PROTOCOL *f,UINTN *bytes,VOID *out) {
  assert(f==&File && *bytes<=65536);
  if(Scenario==3)return EFI_DEVICE_ERROR;
  UINTN n=*bytes;if(n>Length-Position)n=Length-Position;
  if(Scenario==6 && n>1)--n;
  memcpy(out,Content+Position,n);Position+=n;*bytes=n;return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI closeFile(EFI_FILE_PROTOCOL *f){assert(f==&File);++Closes;return EFI_SUCCESS;}
int main(void) {
  Boot.AllocatePool=allocate;Boot.FreePool=release;Root.Open=openFile;File.Read=readFile;File.Close=closeFile;
  for(UINTN i=0;i<sizeof(Expected);++i)Expected[i]=(UINT8)(i*17+3);
  for(Scenario=0;Scenario<8;++Scenario) {
    Position=0;Closes=Allocs=Frees=0;Length=sizeof(Expected);memcpy(Content,Expected,Length);
    if(Scenario==1)Content[65536]^=1;
    if(Scenario==2)Length--;
    if(Scenario==7)Content[Length++]=0xff;
    VOID *out=NULL;EFI_STATUS s=Pad2ReadLinuxFile(&Root,L"test",Expected,sizeof(Expected),&out);
    assert((s==EFI_SUCCESS)==(Scenario==0));assert(Closes==(Scenario==4?0:1));
    if(Scenario==0){assert(out && !memcmp(out,Expected,sizeof(Expected)));release(out);}
    else assert(out==NULL);
    assert(Allocs==Frees);
  }
  VOID *out=(VOID *)1;
  assert(Pad2ReadLinuxFile(&Root,L"test",Expected,0,&out)==EFI_INVALID_PARAMETER && out==NULL);
  assert(Pad2ReadLinuxFile(&Root,L"test",Expected,0x5000001,&out)==EFI_INVALID_PARAMETER);
  puts("PASS: chunked exact-file reads; mismatch, truncation, read/open/allocation failures, short reads, trailing bytes and bounds; all resources released");
  return 0;
}

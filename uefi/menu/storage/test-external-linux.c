/* Production loader exercised with in-memory EFI files and host SHA256.
 * This tests loader control flow, not the ARM64 crypto binary or hardware. */
#include <Uefi.h>
#include <Protocol/SimpleFileSystem.h>
#include <Library/BaseMemoryLib.h>
#include <CommonCrypto/CommonDigest.h>
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "Pad2LinuxManifest.h"
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;
static EFI_SIMPLE_FILE_SYSTEM_PROTOCOL Fs;
static EFI_FILE_PROTOCOL Root,File;
static VOID *mPad2InitrdData;
static UINTN mPad2InitrdBytes;
static jmp_buf Stopped;
static unsigned Scenario,Current,Allocated,Released;
static VOID *Allocations[8];
static UINTN Position,Lengths[5]={192,64,40,2,2};
static UINT8 Files[5][192];
static VOID Pad2Message(CHAR16 *s){(void)s;}
static VOID Pad2Stop(CHAR16 *s,EFI_STATUS status){(void)s;assert(EFI_ERROR(status));longjmp(Stopped,1);}
static UINT32 Pad2Be32(const UINT8 *p){return (UINT32)p[0]<<24|(UINT32)p[1]<<16|(UINT32)p[2]<<8|p[3];}
INTN EFIAPI CompareMem(CONST VOID *a,CONST VOID *b,UINTN n){return memcmp(a,b,n);}
BOOLEAN EFIAPI Sha256HashAll(CONST VOID *data,UINTN n,UINT8 *out){if(Scenario==8)return FALSE;return CC_SHA256(data,(CC_LONG)n,out)!=NULL;}
#include "Pad2ExternalLinuxFiles.h"
static EFI_STATUS EFIAPI allocate(EFI_MEMORY_TYPE type,UINTN n,VOID **p){assert(type==EfiBootServicesData && Allocated<8);*p=malloc(n);assert(*p);Allocations[Allocated++]=*p;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI release(VOID *p){for(unsigned i=0;i<Allocated;++i)if(Allocations[i]==p){free(p);Allocations[i]=NULL;++Released;return EFI_SUCCESS;}assert(0);return EFI_DEVICE_ERROR;}
static EFI_STATUS EFIAPI protocol(EFI_HANDLE h,EFI_GUID *g,VOID **p){(void)g;assert(h==(VOID *)1);*p=&Fs;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI volume(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *f,EFI_FILE_PROTOCOL **r){assert(f==&Fs);*r=&Root;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI openFile(EFI_FILE_PROTOCOL *r,EFI_FILE_PROTOCOL **f,CHAR16 *name,UINT64 mode,UINT64 attr){
 assert(r==&Root && mode==EFI_FILE_MODE_READ && attr==0);UINTN n=0;while(name[n])++n;
 CHAR16 c=name[n-1];Current=c=='N'?0:c=='i'?1:c=='b'?2:c=='z'?3:4;
 if(Scenario==1 && Current==0)return EFI_NOT_FOUND;
 Position=0;*f=&File;return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI readFile(EFI_FILE_PROTOCOL *f,UINTN *n,VOID *out){assert(f==&File);UINTN left=Lengths[Current]-Position;if(*n>left)*n=left;memcpy(out,Files[Current]+Position,*n);Position+=*n;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI closeFile(EFI_FILE_PROTOCOL *f){assert(f==&Root || f==&File);return EFI_SUCCESS;}
static void put32(UINT8 *p,UINT32 v){for(unsigned i=0;i<4;++i)p[i]=(UINT8)(v>>(i*8));}
static void setup(void){
 memset(Files,0,sizeof(Files));memcpy(Files[0],"PD2LNX01",8);put32(Files[0]+8,1);put32(Files[0]+12,4);put32(Files[0]+16,192);
 memcpy(Files[1],"MZ",2);memcpy(Files[1]+56,"ARM\x64",4);
 memcpy(Files[2],"\xd0\x0d\xfe\xed",4);Files[2][7]=40;
 Files[3][0]=0x1f;Files[3][1]=0x8b;
 if(Scenario==5)Files[1][0]=0;
 if(Scenario==6)Files[2][7]=39;
 if(Scenario==7)Files[4][0]=1;
 for(unsigned i=1;i<5;++i){Files[0][28+(i-1)*40]=(UINT8)Lengths[i];CC_SHA256(Files[i],(CC_LONG)Lengths[i],Files[0]+36+(i-1)*40);}
 put32(Files[0]+188,Pad2BsCrc32(Files[0],188));
 if(Scenario==2)Files[0][20]=1;
 if(Scenario==3)Files[1][63]^=1;
 if(Scenario==4)Lengths[3]=1;
}
int main(void){
 Boot.AllocatePool=allocate;Boot.FreePool=release;Boot.HandleProtocol=protocol;
 Fs.OpenVolume=volume;Root.Open=openFile;Root.Close=closeFile;File.Read=readFile;File.Close=closeFile;
 for(Scenario=0;Scenario<9;++Scenario){
  Lengths[3]=2;Allocated=Released=0;setup();
  VOID *dtb=NULL;CHAR16 *cmd=NULL;UINTN kernelBytes=0,commandBytes=0;
  if(setjmp(Stopped)==0){Pad2PrepareExternalLinuxFiles((VOID *)1,&dtb,&cmd,&kernelBytes,&commandBytes);assert(Scenario==0);assert(kernelBytes==64 && commandBytes==2 && mPad2InitrdBytes==2 && dtb && cmd);}
  else assert(Scenario!=0);
  /* A production stop never returns; reclaim its retained allocations here. */
  for(unsigned i=0;i<Allocated;++i)if(Allocations[i])release(Allocations[i]);
  assert(Allocated==Released);
 }
 puts("PASS: production external loader; valid files, missing/corrupt manifest, hash mismatch, truncated data, invalid kernel/DTB/command and crypto failure");
}

#include <Uefi.h>
#include <Protocol/LoadedImage.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <stdio.h>
#define CopyMem memcpy
#define CompareMem memcmp
#define FreePool free
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;
static EFI_GUID gEfiLoadedImageProtocolGuid;
static EFI_SYSTEM_TABLE System,*gST=&System;
static UINT64 NativeSub[5];
static EFI_HANDLE gImageHandle=(VOID *)1;
static jmp_buf Stop;
static UINTN Failure,Starts,Loads,Queries;
static UINT8 Db[0x64000],Vb[0xc000];
static UINT64 Rpmh[20],Cmd[3],Native[10],Npa[20];
static EFI_LOADED_IMAGE_PROTOCOL Dl,Vl;
static VOID Pad2Stop(CHAR16 *M,EFI_STATUS S){(void)M;assert(S);longjmp(Stop,1);}
static VOID CpuDeadLoop(VOID){longjmp(Stop,2);}
static VOID Pad2Message(CHAR16 *T){(void)T;}
static UINT64 *Pad2FwRequire(EFI_GUID *G,UINT64 R,UINTN Slot,CHAR16 *N){(void)R;(void)Slot;
 if(Failure==1)Pad2Stop(N,EFI_NOT_READY);
 switch(G->Data1){case 0xae37b942:return (UINT64 *)(Db+0x290b8);case 0xe1d0b573:return Rpmh;case 0x1c34f691:return Cmd;default:return Native;}}
#include "Pad2VcsDeferred.h"
static EFI_STATUS EFIAPI locate(EFI_GUID *G,VOID *R,VOID **P){(void)R;*P=NULL;
 if(G->Data1==0xb5062be7){Native[9]=(UINTN)NativeSub;NativeSub[4]=1;*P=Native;return EFI_SUCCESS;}
 if(!Starts)return Failure==2?EFI_SUCCESS:EFI_NOT_FOUND;
 *P=Failure==10?Db:Vb+0x9130;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI handles(EFI_LOCATE_SEARCH_TYPE T,EFI_GUID *G,VOID *K,UINTN *N,EFI_HANDLE **H){(void)T;(void)G;(void)K;
 if(Failure==3)return EFI_NOT_FOUND;
 *N=1;*H=malloc(sizeof(**H));(*H)[0]=(VOID *)2;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI handle(EFI_HANDLE H,EFI_GUID *G,VOID **P){(void)G;*P=H==(VOID *)2?(VOID *)&Dl:(VOID *)&Vl;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI load(BOOLEAN B,EFI_HANDLE P,EFI_DEVICE_PATH_PROTOCOL *D,VOID *S,UINTN Z,EFI_HANDLE *H){(void)B;(void)P;(void)D;assert(S==Pad2VcsImage&&Z==sizeof(Pad2VcsImage));Loads++;*H=(VOID *)3;return Failure==8?EFI_LOAD_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI start(EFI_HANDLE H,UINTN *N,CHAR16 **E){(void)H;(void)N;(void)E;Starts++;return Failure==9?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI query(CONST CHAR8 *Name,VOID **H){(void)Name;Queries++;
 *H=Starts?(Failure==11?NULL:(VOID *)1):(Failure==7?(VOID *)1:NULL);return EFI_SUCCESS;}
int main(void){
 Boot.LocateProtocol=locate;Boot.LocateHandleBuffer=handles;Boot.HandleProtocol=handle;Boot.LoadImage=load;Boot.StartImage=start;
 for(Failure=0;Failure<12;Failure++){
  memset(Db,0,sizeof(Db));UINT64 *Dal=(UINT64 *)(Db+0x290b8);Dal[1]=(UINTN)Db+0x14a0;Dal[2]=(UINTN)Db+0x1524;
  Dl.ImageBase=Db;Dl.ImageSize=sizeof(Db);Vl.ImageBase=Vb;Vl.ImageSize=sizeof(Vb);
  if(Failure==4)Dal[1]++;
  UINT32 Id=0x02000163;UINT64 Entry[3]={0,1,(UINTN)&Id};UINT64 Entries=(UINTN)Entry;UINT64 List[2]={1,(UINTN)&Entries};
  if(Failure==5)((UINT64 *)(Db+0x63100))[31]=(UINTN)List;
  if(Failure==6)for(int i=0;i<32;i++)((UINT64 *)(Db+0x63210))[i]=1;
  Rpmh[19]=1;Npa[4]=1;Npa[19]=(UINTN)query;Starts=Loads=Queries=0;
  int Result=setjmp(Stop);if(!Result){Pad2VcsDeferred(Npa);
#ifdef PAD2_VCS_CONTINUE_LOAD
 Result=2;
#else
 assert(0);
#endif
 }
  assert(Result==(Failure?1:2));
  if(Failure&&Failure<=7)assert(!Loads&&!Starts);
  if(Failure==8)assert(Loads==1&&!Starts);
  if(!Failure||Failure>=9)assert(Loads==1&&Starts==1);
 }
 puts("PASS:12 deferred-adapter scenarios; duplicate, capacity, prerequisite and publication failures stop; no retries");
 return 0;
}

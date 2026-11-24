#include <Uefi.h>
#include <Protocol/LoadedImage.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <assert.h>
#include <setjmp.h>
#define CopyMem memcpy
#define CompareMem memcmp
static VOID FreePool(VOID *P){free(P);}
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;static EFI_RUNTIME_SERVICES Runtime,*gRT=&Runtime;
static EFI_SYSTEM_TABLE System,*gST=&System;static EFI_GUID gEfiLoadedImageProtocolGuid;
static EFI_HANDLE gImageHandle=(VOID *)100;
static unsigned Mode,Loads,Starts,NativeCalls,Connects,Waits,Stops;
static jmp_buf Halt;
static UINT8 Image[0x16000];static EFI_LOADED_IMAGE_PROTOCOL Loaded;
static UINT64 Api[20],Native[10],NativeTable[5];
static VOID Pad2Stop(CHAR16 *M,EFI_STATUS S){(void)M;assert(EFI_ERROR(S));Stops++;longjmp(Halt,1);}
static VOID Pad2Message(CHAR16 *M){(void)M;}
static UINTN UnicodeSPrint(CHAR16 *B,UINTN N,CONST CHAR16 *F,...){(void)N;(void)F;B[0]=0;return 0;}
static EFI_STATUS nativeStart(UINT64 *P){assert(P==(VOID *)(Image+0x14550));NativeCalls++;return Mode==24?EFI_DEVICE_ERROR:EFI_SUCCESS;}
#define PAD2_USB_INVOKE_START(P) nativeStart(P)
#include "Pad2UsbHost.h"
static EFI_STATUS EFIAPI locate(EFI_GUID *G,VOID *R,VOID **P){(void)R;*P=NULL;
 switch(G->Data1){
 case 0xe722b03f:if(Mode==2){*P=Api;return EFI_SUCCESS;}return EFI_NOT_FOUND;
 case 0x3e745226:if(Mode==3){*P=Api;return EFI_SUCCESS;}return EFI_NOT_FOUND;
 case 0x157a5c45:if(Mode==4)return EFI_NOT_FOUND;break;
 case 0xb0760469:if(Mode==5)return EFI_NOT_FOUND;break;
 case 0x54b6d3b4:if(Mode==6)return EFI_NOT_FOUND;break;
 case 0x6edc8a6d:if(Mode==7)return EFI_NOT_FOUND;break;
 case 0xb5062be7:*P=Native;return EFI_SUCCESS;
 default:assert(0);
 }*P=Api;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI variable(CHAR16 *N,EFI_GUID *G,UINT32 *A,UINTN *Z,VOID *D){(void)G;(void)A;
 const CHAR16 Expected[]=L"UsbConfigPrimaryPort";assert(!memcmp(N,Expected,sizeof(Expected))&&*Z==1);
 if(Mode==10)return EFI_DEVICE_ERROR;*(UINT8 *)D=Mode==8?4:3;if(Mode==9)*Z=2;return Mode>=8&&Mode<=10?EFI_SUCCESS:EFI_NOT_FOUND;}
static EFI_STATUS EFIAPI load(BOOLEAN B,EFI_HANDLE P,EFI_DEVICE_PATH_PROTOCOL *D,VOID *S,UINTN Z,EFI_HANDLE *H){assert(!B&&P==gImageHandle&&!D&&S&&Z);Loads++;assert(Loads<=5);*H=(VOID *)(UINTN)Loads;return Mode==10+Loads?EFI_LOAD_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI start(EFI_HANDLE H,UINTN *Z,CHAR16 **E){assert((UINTN)H==Loads&&!Z&&!E);Starts++;return Mode==15+Starts?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI handle(EFI_HANDLE H,EFI_GUID *G,VOID **P){
 if(G==&gEfiLoadedImageProtocolGuid){assert(H==(VOID *)5);*P=&Loaded;return EFI_SUCCESS;}
 assert(G->Data1==0xe722b03f);*P=H==(VOID *)20?(VOID *)(Image+0x14550):(VOID *)(Image+0x14420);return EFI_SUCCESS;}
static EFI_STATUS EFIAPI handles(EFI_LOCATE_SEARCH_TYPE T,EFI_GUID *G,VOID *K,UINTN *N,EFI_HANDLE **H){(void)T;(void)K;
 if(G->Data1==0x3e745226){if(Mode==27)return EFI_NOT_FOUND;*N=1;*H=malloc(sizeof(**H));(*H)[0]=(VOID *)21;return EFI_SUCCESS;}
 assert(G->Data1==0xe722b03f);if(Mode==23)return EFI_NOT_FOUND;
 *N=NativeCalls?2:1;*H=malloc(*N*sizeof(**H));(*H)[0]=(VOID *)20;if(*N==2)(*H)[1]=(VOID *)21;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI connect(EFI_HANDLE H,EFI_HANDLE *D,EFI_DEVICE_PATH_PROTOCOL *P,BOOLEAN Recurse){assert(H==(VOID *)21&&D[0]==(VOID *)1&&D[4]==NULL&&!P&&Recurse);Connects++;return Mode==26?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI stall(UINTN N){assert(N==50000);Waits++;return EFI_SUCCESS;}
int main(void){Boot.LocateProtocol=locate;Boot.LocateHandleBuffer=handles;Boot.HandleProtocol=handle;Boot.LoadImage=load;Boot.StartImage=start;Boot.ConnectController=connect;Boot.Stall=stall;Runtime.GetVariable=variable;
 for(Mode=0;Mode<=27;Mode++){mPad2UsbHostActive=mPad2UsbHostAttempted=FALSE;mPad2UsbHostController=NULL;mPad2UsbInternalReady=Mode!=1;
  Loads=Starts=NativeCalls=Connects=Waits=Stops=0;memset(Image,0,sizeof(Image));for(unsigned I=0;I<20;I++)Api[I]=1;Native[9]=(UINTN)NativeTable;NativeTable[4]=1;
  Loaded.ImageBase=Image;Loaded.ImageSize=Mode==21?1:sizeof(Image);UINT64 *C=(VOID *)(Image+0x14550);C[0]=Mode==22?0:0x20001;C[10]=(UINTN)Image+0x15a8;C[11]=(UINTN)Image+0x15f0;
  UINT32 *Host=(VOID *)(Image+0x14420);Host[34]=0;Host[35]=Mode==25?4:1;
  EFI_STATUS S=EFI_SUCCESS;int Term=setjmp(Halt);if(!Term)S=Pad2UsbHostStart();
  if(!Mode){assert(!Term&&S==EFI_SUCCESS&&Loads==5&&Starts==5&&NativeCalls==1&&Connects==1&&Waits==40&&mPad2UsbHostActive);assert(Pad2UsbHostStart()==EFI_SUCCESS&&Loads==5);}
  else if(Mode<=10){assert(!Term&&EFI_ERROR(S)&&!Loads&&!NativeCalls&&!Connects&&!Waits&&!mPad2UsbHostAttempted);}
  else{assert(Term&&Stops==1&&!Waits&&!mPad2UsbHostActive&&mPad2UsbHostAttempted);assert(Pad2UsbHostStart()==EFI_ACCESS_DENIED);}
 }
 puts("PASS:28 production host-adapter cases; no effects before storage/dependency guards, ordered loads, native startup/publication/connect failures terminal, successful start and idempotent rescan");return 0;}

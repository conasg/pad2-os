#include <Uefi.h>
#include <assert.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#define CopyMem memcpy
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;static EFI_GUID mPad2UsbConfigGuid;
static UINT8 Image[0x16000];static UINT8 *mPad2UsbHostBase=Image;static UINT64 *mPad2UsbHostConfig;
static BOOLEAN mPad2UsbHostActive;static EFI_HANDLE mPad2UsbHostController;
static unsigned Mode,Closes,Stops,Uninstalls,Releases;static BOOLEAN Published[3];
static VOID FreePool(VOID *P){free(P);}
static VOID Pad2UsbHostReport(CHAR16 *S,EFI_STATUS E){(void)S;(void)E;}
static void q(UINTN O,UINT64 V){memcpy(Image+O,&V,8);}static void w(UINTN O,UINT32 V){memcpy(Image+O,&V,4);}
static EFI_STATUS EFIAPI closeEvent(EFI_EVENT Event){assert(!Stops&&!Releases);Closes++;assert((UINTN)Event==Closes);return Mode==1&&Closes==2?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS nativeStop(UINT64 *C){assert(C==mPad2UsbHostConfig&&Closes==4&&!Uninstalls&&!Releases);Stops++;if(Mode==2)return EFI_DEVICE_ERROR;q(0x14400,0);w(0x144ac,0x10000);return EFI_SUCCESS;}
static EFI_STATUS nativeRelease(UINT8 *B){assert(B==Image&&Stops==1&&Uninstalls==2&&Closes==4);Releases++;if(Mode!=7)q(0x148b0,0);return EFI_SUCCESS;}
#define PAD2_USB_DMA_IMAGE_BYTES 1
static EFI_STATUS Pad2UsbDmaCleanCheck(VOID){return Mode==10||Mode==11?EFI_DEVICE_ERROR:EFI_SUCCESS;}
#define PAD2_USB_STOP_NATIVE(C) nativeStop(C)
#define PAD2_USB_RELEASE_NATIVE(B) nativeRelease(B)
#include "Pad2UsbHostQuiesce.h"
static EFI_STATUS EFIAPI handles(EFI_LOCATE_SEARCH_TYPE T,EFI_GUID *G,VOID *K,UINTN *N,EFI_HANDLE **H){(void)T;(void)G;(void)K;if(Mode==3)return EFI_DEVICE_ERROR;*N=2;*H=malloc(2*sizeof(**H));(*H)[0]=(VOID *)1;(*H)[1]=(VOID *)2;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI handle(EFI_HANDLE H,EFI_GUID *G,VOID **P){(void)G;assert(Published[(UINTN)H]);*P=(UINTN)H==1?(VOID *)mPad2UsbHostConfig:(VOID *)(Image+0x14420);if(Mode==4&&(UINTN)H==2)*P=Image+0x1000;if(Mode==5)*P=Image+0x14420;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI uninstall(EFI_HANDLE H,EFI_GUID *G,VOID *P){(void)G;(void)P;assert(Stops==1&&!Releases);Uninstalls++;if(Mode==6)return EFI_ACCESS_DENIED;Published[(UINTN)H]=FALSE;return EFI_SUCCESS;}
int main(void){Boot.CloseEvent=closeEvent;Boot.LocateHandleBuffer=handles;Boot.HandleProtocol=handle;Boot.UninstallProtocolInterface=uninstall;
 for(Mode=0;Mode<12;++Mode){memset(Image,0,sizeof(Image));mPad2UsbHostConfig=(VOID *)(Image+0x14550);mPad2UsbHostConfig[11]=(UINTN)Image+0x15f0;mPad2UsbHostActive=TRUE;mPad2UsbQuiesceAttempted=FALSE;mPad2UsbHostController=(VOID *)0x1234;Closes=Stops=Uninstalls=Releases=0;Published[1]=Published[2]=TRUE;
  q(0x148e8,1);q(0x148c0,2);q(0x147c0,3);q(0x147c8,4);q(0x14400,0x1234);w(0x144ac,1);q(0x148b0,0x123456);q(0x14410,0x111);q(0x14418,0x222);
  if(Mode==8)w(0x144ac,4);if(Mode==9)mPad2UsbHostConfig[11]++;
  EFI_STATUS S=Pad2UsbHostQuiesce();assert((S==EFI_SUCCESS)==(Mode==0));
  if(!S){assert(!mPad2UsbHostActive&&Closes==4&&Stops==1&&Uninstalls==2&&Releases==1);UINT64 V=1;memcpy(&V,Image+0x14410,8);assert(!V);memcpy(&V,Image+0x14418,8);assert(!V);}
  if(Mode==10||Mode==11)assert(Stops==1&&!Uninstalls&&!Releases);
  unsigned Counts[]={Closes,Stops,Uninstalls,Releases};assert(EFI_ERROR(Pad2UsbHostQuiesce()));assert(Counts[0]==Closes&&Counts[1]==Stops&&Counts[2]==Uninstalls&&Counts[3]==Releases);
 }
 puts("PASS:12 single-shot native USB stop/unpublish/free/order cases");
}

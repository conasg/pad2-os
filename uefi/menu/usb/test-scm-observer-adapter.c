#include <Uefi.h>
#include <Protocol/GraphicsOutput.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
#define CopyMem memcpy
#define PAD2_USB_SCM_ARM_RVA 0xd000
#define PAD2_USB_SCM_IMAGE_BYTES 0xe000
#define PAD2_USB_SCM_BRANCH 0x1400190f
static UINT8 Image[0xe000];static unsigned Mode,Arms,Closes;
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;EFI_GUID gEfiGraphicsOutputProtocolGuid={0};
static EFI_GRAPHICS_OUTPUT_PROTOCOL G;static EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE M;static EFI_GRAPHICS_OUTPUT_MODE_INFORMATION I;
static EFI_STATUS EFIAPI locate(EFI_GUID *Guid,VOID *Registration,VOID **Out){assert(Guid==&gEfiGraphicsOutputProtocolGuid&&!Registration);*Out=Mode==1?NULL:&G;return Mode==2?EFI_NOT_FOUND:EFI_SUCCESS;}
static VOID Pad2Message(CONST CHAR16 *Text){(void)Text;}
static UINTN UnicodeSPrint(CHAR16 *Text,UINTN Bytes,CONST CHAR16 *Format,...){(void)Bytes;(void)Format;Text[0]=0;return 0;}
static EFI_STATUS arm(UINT8 *B,UINTN F,UINT64 N,UINT32 S,UINT32 H,UINT32 X,UINT32 Y){assert(B==Image&&F==0xd5100000&&N==3000*2120*4&&S==3000&&H==2120&&X==64&&Y==192);Arms++;return Mode==13?EFI_NOT_READY:EFI_SUCCESS;}
static EFI_STATUS snapshot(UINT8 *B,UINT64 *D){assert(B==Image);UINT64 Good[]={0x5041443253434d32,1,1,2,2,0,0x42000206,1,1,2,0,0,0,0,0,0,0,0,0,0,0};memcpy(D,Good,sizeof(Good));if(Mode>=15&&Mode<=25)D[Mode-15]^=1;return Mode==26?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS disarm(UINT8 *B){assert(B==Image);Closes++;return Mode==27?EFI_DEVICE_ERROR:EFI_SUCCESS;}
#define PAD2_SCM_OBSERVER_SCREEN() ((void)0)
#define PAD2_SCM_OBSERVER_ARM(B,F,N,S,H,X,Y) arm(B,F,N,S,H,X,Y)
#define PAD2_SCM_OBSERVER_SNAPSHOT(B,D) snapshot(B,D)
#define PAD2_SCM_OBSERVER_DISARM(B) disarm(B)
#include "Pad2ScmObserver.h"
int main(void){unsigned cases=0;for(Mode=0;Mode<28;++Mode){memset(Image,0,sizeof(Image));Arms=Closes=0;Boot.LocateProtocol=locate;G.Mode=&M;M.Info=&I;M.SizeOfInfo=sizeof(I);M.FrameBufferBase=0xd5100000;M.FrameBufferSize=3000*2120*4;I.HorizontalResolution=3000;I.VerticalResolution=2120;I.PixelsPerScanLine=3000;I.PixelFormat=PixelBlueGreenRedReserved8BitPerColor;UINT32 Branch=PAD2_USB_SCM_BRANCH;UINT64 BS=(UINTN)gBS;memcpy(Image+0x6fcc,&Branch,4);memcpy(Image+0xb5a0,&BS,8);
 if(Mode==3)G.Mode=NULL;if(Mode==4)M.Info=NULL;if(Mode==5)M.SizeOfInfo--;if(Mode==6)M.FrameBufferBase++;if(Mode==7)I.HorizontalResolution--;if(Mode==8)I.VerticalResolution--;if(Mode==9)I.PixelsPerScanLine--;if(Mode==10)I.PixelFormat=PixelBltOnly;if(Mode==11)M.FrameBufferSize--;if(Mode==12)Image[0x6fcc]^=1;if(Mode==14)Image[0xb5a0]^=1;
 EFI_STATUS S=Pad2ScmObserverBegin(Image,sizeof(Image));assert((S==EFI_SUCCESS)==(Mode==0||Mode>=15));if(Mode&&Mode<15)assert(Arms==(Mode==13));
 S=Pad2ScmObserverEnd(Image);assert((S==EFI_SUCCESS)==(Mode<15));assert(Closes==1);cases++;
 }assert(Pad2ScmObserverBegin(NULL,sizeof(Image))==EFI_UNSUPPORTED);assert(Pad2ScmObserverBegin(Image,0)==EFI_UNSUPPORTED);printf("PASS: %u SCM observer image/GOP/ABI/arm/result/disarm guards\n",cases+2);}

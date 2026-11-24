#include <Uefi.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
#define CopyMem memcpy
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;
static UINT8 Image[0x16000];static UINT64 Core[25],Port[4],Api[4],Domain[8];
static unsigned Mode,Calls,Messages;
static VOID Pad2Message(CONST CHAR16 *Text){(void)Text;Messages++;}
static VOID Pad2UsbHostReport(CHAR16 *Text,EFI_STATUS Status){(void)Text;(void)Status;Messages++;}
static UINTN UnicodeSPrint(CHAR16 *Text,UINTN Bytes,CONST CHAR16 *Format,...){(void)Bytes;(void)Format;Text[0]=0;return 0;}
static EFI_STATUS Pad2OsRange(CONST VOID *P,UINTN N,UINTN Align,BOOLEAN Static){assert(Align==8);if(P==Core){assert(N==200&&!Static);return Mode==1?EFI_COMPROMISED_DATA:EFI_SUCCESS;}if(P==Port){assert(N==32&&!Static);return Mode==2?EFI_COMPROMISED_DATA:EFI_SUCCESS;}if(P==Domain){assert(N==64&&!Static);return Mode==17?EFI_COMPROMISED_DATA:EFI_SUCCESS;}assert(P==Api&&N==32&&Static);return Mode==15?EFI_UNSUPPORTED:EFI_SUCCESS;}
static EFI_STATUS coreExit(VOID *P){assert(P==Core&&Calls++==0);return Mode==5?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI release(VOID *P){if(P==Core){assert(Calls++==1);return Mode==6?EFI_INVALID_PARAMETER:EFI_SUCCESS;}assert(P==Port&&Calls++==2);return Mode==7?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static UINT32 EFIAPI detach(UINTN D,CONST CHAR8 *Name,UINT32 Arid,UINT32 Mask){assert(D==(UINTN)Domain&&Name==(CONST CHAR8 *)Image+0x10d53&&Arid==0x03000000U&&Mask==0&&Calls++==3);return Mode==8?7:0;}
static UINT32 destroy(UINT64 *T,UINTN D){assert(T==Api&&D==(UINTN)Domain&&Calls++==(Mode==10?3:4));return Mode==9?5:0;}
#define PAD2_USB_IOMMU_IDENTITY(T) (Mode==16?EFI_UNSUPPORTED:EFI_SUCCESS)
#define PAD2_USB_CORE_EXIT_CALL(C) coreExit(C)
#define PAD2_USB_DOMAIN_DESTROY_CALL(T,D) destroy(T,D)
#include "Pad2UsbNativeRelease.h"
static void q(UINTN O,UINT64 V){memcpy(Image+O,&V,8);}
static UINT64 get(UINTN O){UINT64 V;memcpy(&V,Image+O,8);return V;}
int main(void){for(Mode=0;Mode<18;++Mode){memset(Image,0,sizeof(Image));memset(Core,0,sizeof(Core));memset(Port,0,sizeof(Port));Core[12]=(UINTN)Image+0xa250;Api[1]=4;Api[3]=(UINTN)detach;Boot.FreePool=release;
 q(0x14410,(UINTN)Core);q(0x14418,(UINTN)Port);q(0x14820,(UINTN)gBS);q(0x148b0,(UINTN)Domain);q(0x148a8,(UINTN)Api);Image[0x148b8]=Image[0x148b9]=1;Calls=Messages=0;
 if(Mode==3)Core[12]++;if(Mode==4)q(0x14820,0);if(Mode==10)Image[0x148b9]=0;if(Mode==11){Image[0x148b8]=Image[0x148b9]=0;q(0x148b0,0);}if(Mode==12)Image[0x148b8]=2;if(Mode==13)Api[1]=0;if(Mode==14)q(0x148b0,0);
 EFI_STATUS S=Pad2UsbNativeReleaseChecked(Image);assert((S==EFI_SUCCESS)==(Mode==0||Mode==10||Mode==11));
 if(!S){assert(!get(0x14410)&&!get(0x14418)&&!get(0x148b0)&&!Image[0x148b8]&&!Image[0x148b9]);assert(Calls==(Mode==10?4:Mode==11?3:5));}
 if(Mode==5)assert(Calls==1&&get(0x14410));if(Mode==6)assert(Calls==2&&get(0x14410)&&get(0x14418));if(Mode==7)assert(Calls==3&&!get(0x14410)&&get(0x14418));if(Mode==8)assert(Calls==4&&!get(0x14410)&&!get(0x14418)&&Image[0x148b9]);if(Mode==9)assert(Calls==5&&!Image[0x148b9]&&get(0x148b0));
 if(Mode>=12||Mode==1||Mode==2||Mode==3||Mode==4)assert(!Calls);
 Pad2UsbNativeReleaseExplain();assert(Messages);
 }
 puts("PASS: 18 checked native object/domain release ownership/order/status cases");
}

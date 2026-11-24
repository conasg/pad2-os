/* Integration harness: real QEMU xHCI + exact candidate generic driver assets.
 * Qualcomm configuration/PCI is covered separately by native ARM replay. */
#include <Uefi.h>
#include <Protocol/DevicePath.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/Usb2HostController.h>
#include <Protocol/PciIo.h>
static EFI_BOOT_SERVICES *gBS;static EFI_SYSTEM_TABLE *gST;static EFI_HANDLE gImageHandle;
static void *copy(void *d,const void*s,UINTN n){UINT8*a=d;const UINT8*b=s;while(n--)*a++=*b++;return d;}
static VOID FreePool(VOID *p){gBS->FreePool(p);}
static EFI_DEVICE_PATH_PROTOCOL *DevicePathFromHandle(EFI_HANDLE H){EFI_GUID g=EFI_DEVICE_PATH_PROTOCOL_GUID;VOID *P=NULL;gBS->HandleProtocol(H,&g,&P);return P;}
static BOOLEAN IsDevicePathValid(CONST EFI_DEVICE_PATH_PROTOCOL *V,UINTN Max){CONST UINT8 *p=(VOID *)V;for(UINTN at=0;at<Max;){if(Max-at<4)return FALSE;UINTN n=p[at+2]|((UINTN)p[at+3]<<8);if(n<4||n>Max-at)return FALSE;if(p[at]==0x7f&&p[at+1]==0xff)return n==4;at+=n;}return FALSE;}
static UINTN GetDevicePathSize(CONST EFI_DEVICE_PATH_PROTOCOL *V){CONST UINT8 *p=(VOID *)V;UINTN at=0;while(at<4096){UINTN n=p[at+2]|((UINTN)p[at+3]<<8);at+=n;if(p[at-n]==0x7f&&p[at-n+1]==0xff)return at;}return 0;}
static EFI_DEVICE_PATH_PROTOCOL *FileDevicePath(EFI_HANDLE H,CONST CHAR16 *Name){EFI_DEVICE_PATH_PROTOCOL *V=DevicePathFromHandle(H);if(!V||!IsDevicePathValid(V,4096))return NULL;UINTN n=GetDevicePathSize(V),chars=0;while(Name[chars])chars++;UINTN len=4+(chars+1)*2;UINT8*p=NULL;if(EFI_ERROR(gBS->AllocatePool(EfiBootServicesData,n+len,(VOID **)&p)))return NULL;copy(p,V,n-4);p[n-4]=4;p[n-3]=4;p[n-2]=(UINT8)len;p[n-1]=(UINT8)(len>>8);copy(p+n,Name,(chars+1)*2);UINT8 End[]={0x7f,0xff,4,0};copy(p+n-4+len,End,4);return (VOID *)p;}
#include "Pad2UsbPortSnapshot.h"
#include "Pad2UsbTrace.h"
#ifdef DMA_BOUNCE
#include "vm-dma-bounce.h"
#endif
#include "Pad2UsbHostImages.h"
#include "Pad2UsbMenu.h"
#ifndef SCENARIO
#define SCENARIO 0
#endif
static void text(CHAR16 *S){gST->ConOut->OutputString(gST->ConOut,S);}
static void finish(BOOLEAN ok){text(ok?L"PAD2 USB VM SUITE PASS\r\n":L"PAD2 USB VM SUITE FAIL\r\n");gST->RuntimeServices->ResetSystem(EfiResetShutdown,ok?EFI_SUCCESS:EFI_ABORTED,0,NULL);for(;;);}
static void Pad2Stop(CHAR16 *Message,EFI_STATUS Status){(void)Message;(void)Status;finish(FALSE);}
#include "Pad2UsbHandoff.h"
static unsigned cleanup_count;
static EFI_HANDLE mController;
static EFI_STATUS EFIAPI cleanup(VOID *Context){
 (void)Context;cleanup_count++;if(cleanup_count!=1)return EFI_ALREADY_STARTED;
 EFI_STATUS S=gBS->DisconnectController(mController,NULL,NULL);
 if(EFI_ERROR(S))return S;
 text(L"PAD2 EXACT USB STACK DISCONNECTED\r\n");
#ifdef DMA_BOUNCE
 if(mVmDma.Poisoned)return EFI_DEVICE_ERROR;
 for(UINTN I=0;I<PAD2_DMA_SLOTS;++I)if(mVmDma.Slot[I].Used)return EFI_NOT_READY;
 for(UINTN I=0;I<128;++I)if(mVmCommonMappings[I])return EFI_NOT_READY;
 text(L"PAD2 STREAMING DMA CLEANUP PASS\r\n");
#endif

 VOID *P=NULL;S=gBS->AllocatePool(EfiBootServicesData,4096,&P);
 if(!EFI_ERROR(S))gBS->FreePool(P);return S;
}
EFI_STATUS EFIAPI EfiMain(EFI_HANDLE Image,EFI_SYSTEM_TABLE *System){gST=System;gBS=System->BootServices;gImageHandle=Image;text(L"PAD2 USB VM SUITE BEGIN\r\n");
 EFI_GUID PciGuid=EFI_PCI_IO_PROTOCOL_GUID;EFI_HANDLE *H=NULL,Controller=NULL;UINTN N=0;EFI_STATUS S=gBS->LocateHandleBuffer(ByProtocol,&PciGuid,NULL,&N,&H);
 if(!EFI_ERROR(S))for(UINTN i=0;i<N;i++){EFI_PCI_IO_PROTOCOL *P=NULL;UINT32 Class=0;S=gBS->HandleProtocol(H[i],&PciGuid,(VOID **)&P);if(!EFI_ERROR(S)&&P&&!EFI_ERROR(P->Pci.Read(P,EfiPciIoWidthUint32,8,1,&Class))&&(Class>>8)==0x0c0330){Controller=H[i];break;}}
 if(H)FreePool(H);if(!Controller)finish(FALSE);mController=Controller;
 /* Force the candidate's own standard stack to own the controller, replacing
  * resident VM drivers; the internal boot volume is VirtIO, not USB. */
 gBS->DisconnectController(Controller,NULL,NULL);
#ifdef DMA_BOUNCE
 EFI_PCI_IO_PROTOCOL *DmaPci=NULL;if(gBS->HandleProtocol(Controller,&PciGuid,(VOID **)&DmaPci)!=EFI_SUCCESS||!DmaPci)finish(FALSE);
 mVmOriginalMap=DmaPci->Map;mVmOriginalUnmap=DmaPci->Unmap;DmaPci->Map=vmMap;DmaPci->Unmap=vmUnmap;
#endif

 CONST VOID *Data[]={Pad2UsbXhciImage,Pad2UsbBusImage,Pad2UsbMassImage};UINTN Bytes[]={sizeof(Pad2UsbXhciImage),sizeof(Pad2UsbBusImage),sizeof(Pad2UsbMassImage)};
 EFI_HANDLE Drivers[4]={0};for(UINTN i=0;i<3;i++){S=gBS->LoadImage(FALSE,Image,NULL,(VOID *)Data[i],Bytes[i],&Drivers[i]);if(EFI_ERROR(S))finish(FALSE);S=gBS->StartImage(Drivers[i],NULL,NULL);if(EFI_ERROR(S))finish(FALSE);}
 S=gBS->ConnectController(Controller,Drivers,NULL,TRUE);if(EFI_ERROR(S))finish(FALSE);text(L"PAD2 EXACT USB STACK CONNECTED\r\n");
 for(UINTN i=0;i<40;i++)gBS->Stall(50000);Pad2UsbScan();
 PAD2_USB_PORT_SNAPSHOT Snapshot;Pad2UsbPortSnapshot(gBS,Controller,&Snapshot);
 if(Snapshot.HostStatus||Snapshot.CapsStatus||Snapshot.StateStatus||Snapshot.BusStatus||Snapshot.PciStatus||Snapshot.RegisterStatus||!Snapshot.ReadPorts)finish(FALSE);
 UINTN Connected=0;for(UINTN i=0;i<Snapshot.ReadPorts;i++){if(Snapshot.PortStatus[i])finish(FALSE);if(Snapshot.Port[i]&1)Connected++;}
 if((Connected!=0)!=(SCENARIO!=1))finish(FALSE);text(L"PAD2 PASSIVE PORT SNAPSHOT PASS\r\n");
#ifdef DMA_BOUNCE
 if(mVmDma.Poisoned||(SCENARIO!=1&&(!mVmDma.Maps||!mVmDma.Unmaps)))finish(FALSE);text(L"PAD2 STREAMING DMA ENUMERATION PASS\r\n");
#endif

#ifdef REQUIRE_TRACE
 EFI_GUID TraceGuid[]={PAD2_USB_XHC_TRACE_GUID,PAD2_USB_BUS_TRACE_GUID};
 for(UINTN i=0;i<2;++i){PAD2_USB_TRACE *Trace=NULL;PAD2_USB_TRACE_VIEW View;
  if(gBS->LocateProtocol(&TraceGuid[i],NULL,(VOID **)&Trace)!=EFI_SUCCESS||!Trace)finish(FALSE);
  EFI_TPL Old=gBS->RaiseTPL(TPL_NOTIFY);S=Pad2UsbTraceRead(Trace,&View);gBS->RestoreTPL(Old);
  if(S!=EFI_SUCCESS||(SCENARIO!=1&&!View.Total))finish(FALSE);
 }
 text(L"PAD2 DRIVER TRACE SNAPSHOT PASS\r\n");
#endif

 if(SCENARIO==1||SCENARIO==2){if(mPad2UsbCount)finish(FALSE);text(L"PAD2 EXPECTED NO USB FALLBACK\r\n");finish(TRUE);}
 if(mPad2UsbCount!=1)finish(FALSE);text(L"PAD2 USB FALLBACK FOUND\r\n");
 S=Pad2UsbArmHandoff(cleanup,NULL);if(EFI_ERROR(S))finish(FALSE);
 S=Pad2UsbLaunch(0);
 if(SCENARIO!=4){Pad2UsbScan();if(mPad2UsbCount!=1)finish(FALSE);text(L"PAD2 USB LIVE RESCAN PASSED\r\n");}
 Pad2UsbChildReturned();if(cleanup_count!=1||mPad2UsbExitArmed)finish(FALSE);
 if(SCENARIO==4)finish(FALSE);
 if(SCENARIO==3){if(!EFI_ERROR(S))finish(FALSE);text(L"PAD2 WRONG ARCHITECTURE REJECTED\r\n");}
 else{if(EFI_ERROR(S))finish(FALSE);text(L"PAD2 USB CHILD RETURNED\r\n");}
 Pad2UsbScan();if(mPad2UsbCount)finish(FALSE);text(L"PAD2 USB DISCONNECTED RESCAN PASSED\r\n");finish(TRUE);return EFI_SUCCESS;
}

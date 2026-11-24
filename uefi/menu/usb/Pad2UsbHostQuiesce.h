#ifndef PAD2_USB_STOP_NATIVE
#define PAD2_USB_STOP_NATIVE(C) ((EFI_STATUS(EFIAPI *)(VOID *,UINT32,UINT32))(UINTN)(C)[11])((C),0,1)
#endif
#ifndef PAD2_USB_RELEASE_NATIVE
#include "Pad2UsbNativeRelease.h"
#define PAD2_USB_RELEASE_NATIVE(B) Pad2UsbNativeReleaseChecked(B)
#endif
STATIC BOOLEAN mPad2UsbQuiesceAttempted;
STATIC EFI_STATUS Pad2UsbHostQuiesce(VOID) {
 if(!mPad2UsbHostActive||!mPad2UsbHostConfig||!mPad2UsbHostBase)return EFI_NOT_READY;
 if(mPad2UsbQuiesceAttempted)return EFI_ACCESS_DENIED;
 mPad2UsbQuiesceAttempted=TRUE;
 UINT8 *B=mPad2UsbHostBase;UINTN Base=(UINTN)B;
 if(mPad2UsbHostConfig[11]!=Base+0x15f0)return EFI_COMPROMISED_DATA;
 /* Close all four native role/timer/exit events successfully before driver
  * stop. Native17b8 ignores CloseEvent errors and is NOT idempotent, so it must
  * never be called a second time by a lingering ExitBootServices event. */
 CONST UINTN Events[]={0x148e8,0x148c0,0x147c0,0x147c8};
 for(UINTN I=0;I<ARRAY_SIZE(Events);++I){UINT64 Event=0;CopyMem(&Event,B+Events[I],8);
  if(Event){EFI_STATUS S=gBS->CloseEvent((EFI_EVENT)(UINTN)Event);if(S!=EFI_SUCCESS)return S;Event=0;CopyMem(B+Events[I],&Event,8);}
 }
 UINT64 Handle=0;UINT32 Role=0;CopyMem(&Handle,B+0x14400,8);CopyMem(&Role,B+0x144ac,4);
 if(Handle!=(UINTN)mPad2UsbHostController||Role!=1)return EFI_COMPROMISED_DATA;
 Pad2UsbHostReport(L"Disconnecting native USB host",EFI_SUCCESS);
 EFI_STATUS S=PAD2_USB_STOP_NATIVE(mPad2UsbHostConfig);
 if(S!=EFI_SUCCESS)return S;
#ifdef PAD2_USB_DMA_IMAGE_BYTES
 S=Pad2UsbDmaCleanCheck();if(S!=EFI_SUCCESS)return S;
#endif
 /* Native EBS release frees core/port objects without nulling them. Remove
  * every owned configuration interface first; never leave a callable protocol
  * pointing at those objects while Boot Services remain available. */
 EFI_HANDLE *Published=NULL;UINTN N=0;BOOLEAN Global=FALSE;
 S=gBS->LocateHandleBuffer(ByProtocol,&mPad2UsbConfigGuid,NULL,&N,&Published);
 if(S!=EFI_SUCCESS)return S;
 for(UINTN I=0;I<N;++I){VOID *P=NULL;
  S=gBS->HandleProtocol(Published[I],&mPad2UsbConfigGuid,&P);
  if(S!=EFI_SUCCESS||(P!=mPad2UsbHostConfig&&P!=B+0x14420)){FreePool(Published);return EFI_COMPROMISED_DATA;}
  if(P==mPad2UsbHostConfig)Global=TRUE;
 }
 if(!Global){FreePool(Published);return EFI_COMPROMISED_DATA;}
 Pad2UsbHostReport(L"Removing stopped USB configuration interfaces",EFI_SUCCESS);
 for(UINTN I=0;I<N;++I){VOID *P=NULL;S=gBS->HandleProtocol(Published[I],&mPad2UsbConfigGuid,&P);
  if(S==EFI_SUCCESS)S=gBS->UninstallProtocolInterface(Published[I],&mPad2UsbConfigGuid,P);
  if(S!=EFI_SUCCESS){FreePool(Published);return S;}
 }
 FreePool(Published);
 /* Same original core/port/IOMMU release that otherwise runs on EBS. Driver
  * stop above already halted xHCI and removed its USB children. */
 Pad2UsbHostReport(L"Releasing native USB core and IOMMU resources",EFI_SUCCESS);
 S=PAD2_USB_RELEASE_NATIVE(B);if(S!=EFI_SUCCESS)return S;
 Pad2UsbHostReport(L"Native USB release completed",EFI_SUCCESS);
 CopyMem(&Handle,B+0x14400,8);CopyMem(&Role,B+0x144ac,4);
 if(Handle||Role!=0x10000)return EFI_DEVICE_ERROR;
 CopyMem(&Handle,B+0x148b0,8);if(Handle)return EFI_DEVICE_ERROR;
 for(UINTN I=0;I<ARRAY_SIZE(Events);++I){CopyMem(&Handle,B+Events[I],8);if(Handle)return EFI_DEVICE_ERROR;}
 UINT64 Zero=0;CopyMem(B+0x14410,&Zero,8);CopyMem(B+0x14418,&Zero,8);
 mPad2UsbHostActive=FALSE;return EFI_SUCCESS;
}

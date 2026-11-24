/* Explicit deferred host activation. Assets are build-time hash pinned.
 * The basic host probe keeps native exit cleanup. The combined power candidate
 * disconnects children and invokes that same release once BEFORE actual EBS,
 * while Boot Services remain live. No persistent port-mode override. */
#include <Protocol/LoadedImage.h>
#include <Protocol/DriverBinding.h>
#include <Protocol/Usb2HostController.h>
#include "Pad2UsbHostImages.h"
#ifdef PAD2_USB_CHARGER_ON_DEMAND
#include "Pad2UsbChargerImages.h" /* Pad2UsbChargerImage, Pad2UsbChargerExImage */
#endif
#ifdef PAD2_USB_FIRMWARE
#include "Pad2UsbPower.h"
#else
#include "Pad2NativeService.h"
#endif
STATIC BOOLEAN mPad2UsbHostActive,mPad2UsbHostAttempted,mPad2UsbInternalReady;
STATIC EFI_HANDLE mPad2UsbHostController;
#ifdef PAD2_USB_FIRMWARE
STATIC UINT64 *mPad2UsbHostConfig;STATIC UINT8 *mPad2UsbHostBase;
#endif
#ifdef PAD2_USB_DMA_IMAGE_BYTES
STATIC UINT8 *mPad2UsbDmaImage;
STATIC EFI_STATUS Pad2UsbDmaReport(UINT64 *D) {
 if(!mPad2UsbDmaImage)return EFI_NOT_READY;
 EFI_STATUS S=((EFI_STATUS(EFIAPI *)(UINT64 *))(UINTN)(mPad2UsbDmaImage+PAD2_USB_DMA_DIAGNOSTICS_RVA))(D);
 return S==EFI_SUCCESS&&D[0]==0x50414432444d4131ULL?EFI_SUCCESS:EFI_COMPROMISED_DATA;
}
STATIC EFI_STATUS Pad2UsbDmaCleanCheck(VOID) {
 UINT64 D[8]={0};EFI_STATUS S=Pad2UsbDmaReport(D);
 return S==EFI_SUCCESS&&!D[3]&&!D[4]?EFI_SUCCESS:EFI_DEVICE_ERROR;
}
#endif
STATIC UINTN mPad2UsbHostStage;
STATIC CHAR8 mPad2UsbHostDetail[96];
STATIC EFI_GUID mPad2UsbConfigGuid={0xe722b03f,0xb250,0x42ce,{0x8e,0xbd,0x5b,0xd5,0x18,0x12,0xd0,0x37}};
STATIC VOID Pad2UsbHostReport(CHAR16 *What,EFI_STATUS Status) {
 UINTN I=0;for(;What[I]&&I<sizeof(mPad2UsbHostDetail)-1;++I)mPad2UsbHostDetail[I]=What[I]<128?(CHAR8)What[I]:'?';mPad2UsbHostDetail[I]=0;
 CHAR16 Text[192];UnicodeSPrint(Text,sizeof(Text),L"USB stage %u: %s: %r\r\n",(UINT32)mPad2UsbHostStage,What,Status);Pad2Message(Text);
}
STATIC EFI_STATUS Pad2UsbNeed(EFI_GUID *Guid,UINTN Slot) {
 UINT64 *P=NULL;EFI_STATUS S=gBS->LocateProtocol(Guid,NULL,(VOID **)&P);
 return EFI_ERROR(S)?S:!P||!P[Slot]?EFI_UNSUPPORTED:EFI_SUCCESS;
}
STATIC EFI_STATUS Pad2UsbHostPrerequisites(VOID) {
 EFI_GUID Host=EFI_USB2_HC_PROTOCOL_GUID;
 VOID *P=NULL;
 EFI_STATUS S=gBS->LocateProtocol(&mPad2UsbConfigGuid,NULL,&P);
 if(S!=EFI_NOT_FOUND)return EFI_ALREADY_STARTED;
 P=NULL;S=gBS->LocateProtocol(&Host,NULL,&P);if(S!=EFI_NOT_FOUND)return EFI_ALREADY_STARTED;
 EFI_GUID Needs[]={
  {0x157a5c45,0x21b2,0x43c5,{0xba,0x7c,0x82,0x2f,0xee,0x5f,0xe5,0x99}},
  {0xb0760469,0x970c,0x487a,{0xa4,0xb5,0x28,0xdb,0x7b,0x45,0xce,0xf1}},
  {0x54b6d3b4,0x5d33,0x4f91,{0x86,0x00,0x6c,0x41,0xd5,0xde,0xb1,0x9a}},
  {0x6edc8a6d,0x2663,0x43cd,{0x90,0xff,0x46,0x21,0xff,0xd1,0x0d,0xf5}}};
 CHAR16 *Names[]={L"Platform information",L"Chip information",L"IOMMU provider",L"USB power controller"};
 for(UINTN I=0;I<ARRAY_SIZE(Needs);++I){S=Pad2UsbNeed(&Needs[I],I==3?4:1);Pad2UsbHostReport(Names[I],S);if(EFI_ERROR(S))return S;}
 /* Native constructors use the same protocol/GUID-HOB service[9] resolver. */
 Pad2CheckNativeService();
 if(!gRT||!gRT->GetVariable)return EFI_UNSUPPORTED;
 EFI_GUID Private={0x882f8c2b,0x9646,0x435f,{0x8d,0xe5,0xf2,0x08,0xff,0x80,0xc1,0xbd}};
 UINT8 Mode=0;UINTN Size=1;S=gRT->GetVariable(L"UsbConfigPrimaryPort",&Private,NULL,&Size,&Mode);
 if(S!=EFI_NOT_FOUND && (EFI_ERROR(S)||Size!=1||(Mode!=1&&Mode!=3))) {
  Pad2UsbHostReport(L"Primary port override prevents host mode",EFI_ERROR(S)?S:EFI_UNSUPPORTED);return EFI_UNSUPPORTED;
 }
 return EFI_SUCCESS;
}
STATIC EFI_STATUS Pad2UsbLoadDriver(CONST VOID *Data,UINTN Bytes,EFI_HANDLE *Image,CHAR16 *Name) {
 EFI_STATUS S=gBS->LoadImage(FALSE,gImageHandle,NULL,(VOID *)Data,Bytes,Image);
 if(!EFI_ERROR(S))S=gBS->StartImage(*Image,NULL,NULL);
 Pad2UsbHostReport(Name,S);return S;
}
#ifndef PAD2_USB_INVOKE_START
#define PAD2_USB_INVOKE_START(P) ((EFI_STATUS(EFIAPI *)(VOID *,UINT32,UINT32))(UINTN)(P)[10])((P),0,1)
#endif
STATIC EFI_STATUS Pad2UsbHostStart(VOID) {
 if(mPad2UsbHostActive)return EFI_SUCCESS;
 if(mPad2UsbHostAttempted){Pad2UsbHostReport(L"USB session ended; reboot to retry",EFI_ACCESS_DENIED);return EFI_ACCESS_DENIED;}
 mPad2UsbHostStage=1;mPad2UsbHostDetail[0]=0;
#ifndef PAD2_STOCK_UFS /* the daily menu keeps the Shelf and its spinner on screen */
 if(gST->ConOut){gST->ConOut->ClearScreen(gST->ConOut);gST->ConOut->SetCursorPosition(gST->ConOut,0,0);}
#endif
 if(!mPad2UsbInternalReady)return EFI_NOT_READY;
#ifdef PAD2_USB_CHARGER_ON_DEMAND
 /* Fast start leaves Qualcomm's charger drivers out of the boot (1.7 s). Start them
  * only now: ChargerExDxe publishes the "USB power controller" protocol that the
  * native USB configuration driver uses. PAD2_USB_CHARGER_EX_ONLY tests whether
  * QcomChargerDxe is needed at all. Any failure leaves USB off (nothing powered yet). */
 {
  /* Each image is started at most once per boot, even after a partial failure. */
  STATIC BOOLEAN ChargerTried,ExTried;EFI_HANDLE Image=NULL;EFI_STATUS L=EFI_SUCCESS;
#ifndef PAD2_USB_CHARGER_EX_ONLY
  if(!ChargerTried){ChargerTried=TRUE;L=Pad2UsbLoadDriver(Pad2UsbChargerImage,sizeof(Pad2UsbChargerImage),&Image,L"Charger driver");}
  if(EFI_ERROR(L)){mPad2UsbHostAttempted=TRUE;return L;}
#endif
  if(!ExTried){ExTried=TRUE;L=Pad2UsbLoadDriver(Pad2UsbChargerExImage,sizeof(Pad2UsbChargerExImage),&Image,L"USB power controller driver");}
  if(EFI_ERROR(L)){mPad2UsbHostAttempted=TRUE;return L;}
 }
#endif
 EFI_STATUS S=Pad2UsbHostPrerequisites();
 if(EFI_ERROR(S)){if(!mPad2UsbHostDetail[0])Pad2UsbHostReport(L"Prerequisites",S);return S;}
 /* From the first native/driver entry onward any error is terminal. */
 mPad2UsbHostAttempted=TRUE;
#ifdef PAD2_USB_FIRMWARE
 if(!Pad2UsbPowerBegin()){
#ifdef PAD2_STOCK_UFS
  /* Hot-plug: the only non-terminal refusal is a cable already supplying power. */
  Pad2UsbHostReport(L"A cable is powering the USB port. Unplug it and restart to try again",EFI_ACCESS_DENIED);
  return EFI_ACCESS_DENIED;
#else
  Pad2UsbHostReport(L"No USB drive found, so USB is off again. Restart to try again",EFI_NOT_FOUND);
  return EFI_NOT_FOUND;
#endif
 }
#endif
 EFI_HANDLE Pci=NULL,Host=NULL,Bus=NULL,Mass=NULL,ConfigImage=NULL;
 CONST VOID *Images[]={Pad2UsbPciImage,Pad2UsbXhciImage,Pad2UsbBusImage,Pad2UsbMassImage,Pad2UsbConfigImage};
 UINTN Sizes[]={sizeof(Pad2UsbPciImage),sizeof(Pad2UsbXhciImage),sizeof(Pad2UsbBusImage),sizeof(Pad2UsbMassImage),sizeof(Pad2UsbConfigImage)};
 EFI_HANDLE *Handles[]={&Pci,&Host,&Bus,&Mass,&ConfigImage};
 CHAR16 *Names[]={L"Native PCI binding",L"Standard xHCI binding",L"Standard USB bus binding",L"Standard mass-storage binding",L"Native USB configuration"};
 for(UINTN I=0;I<5;++I){mPad2UsbHostStage=I+2;S=Pad2UsbLoadDriver(Images[I],Sizes[I],Handles[I],Names[I]);if(EFI_ERROR(S))Pad2Stop(Names[I],S);}
#ifdef PAD2_USB_DMA_IMAGE_BYTES
 EFI_LOADED_IMAGE_PROTOCOL *DmaLoaded=NULL;
 S=gBS->HandleProtocol(Pci,&gEfiLoadedImageProtocolGuid,(VOID **)&DmaLoaded);
 if(S!=EFI_SUCCESS||!DmaLoaded||DmaLoaded->ImageSize!=PAD2_USB_DMA_IMAGE_BYTES||!DmaLoaded->ImageBase)Pad2Stop(L"Native streaming DMA adapter image",EFI_UNSUPPORTED);
 UINT8 *DmaBase=DmaLoaded->ImageBase;UINT64 Map=0,Unmap=0;CopyMem(&Map,DmaBase+0x8170,8);CopyMem(&Unmap,DmaBase+0x8178,8);
 if(Map!=(UINTN)DmaBase+PAD2_USB_DMA_MAP_RVA||Unmap!=(UINTN)DmaBase+PAD2_USB_DMA_UNMAP_RVA)Pad2Stop(L"Native streaming DMA adapter identity",EFI_COMPROMISED_DATA);
 mPad2UsbDmaImage=DmaBase;
#endif
 mPad2UsbHostStage=7;
 EFI_LOADED_IMAGE_PROTOCOL *Loaded=NULL;
 S=gBS->HandleProtocol(ConfigImage,&gEfiLoadedImageProtocolGuid,(VOID **)&Loaded);
 if(EFI_ERROR(S)||!Loaded||Loaded->ImageSize<0x14920)Pad2Stop(L"USB configuration loaded image",EFI_UNSUPPORTED);
 UINT8 *Base=Loaded->ImageBase;UINT64 *Config=(VOID *)(Base+0x14550);
 if(Config[0]!=0x20001||Config[10]!=(UINTN)Base+0x15a8||Config[11]!=(UINTN)Base+0x15f0)
  Pad2Stop(L"USB configuration identity",EFI_COMPROMISED_DATA);
#ifdef PAD2_USB_FIRMWARE
 mPad2UsbHostConfig=Config;mPad2UsbHostBase=Base;
#endif
 /* Match protocol publication to our exact private image, not another driver. */
 EFI_HANDLE *Published=NULL;UINTN N=0;BOOLEAN Found=FALSE;
 S=gBS->LocateHandleBuffer(ByProtocol,&mPad2UsbConfigGuid,NULL,&N,&Published);
 if(!EFI_ERROR(S))for(UINTN I=0;I<N;++I){VOID *Q=NULL;if(!EFI_ERROR(gBS->HandleProtocol(Published[I],&mPad2UsbConfigGuid,&Q))&&Q==Config)Found=TRUE;}
 if(Published)FreePool(Published);
 if(!Found)Pad2Stop(L"USB configuration publication",EFI_COMPROMISED_DATA);
 mPad2UsbHostStage=8;
 Pad2UsbHostReport(L"Starting core 0 in native host mode 1",EFI_SUCCESS);
 S=PAD2_USB_INVOKE_START(Config);
 if(EFI_ERROR(S))Pad2Stop(L"Start USB host core",S);
 /* Native Start publishes a host client and invokes ConnectController. Select
  * only its exact per-core host interface (core0/role1), never connect all PCI. */
 Published=NULL;N=0;S=gBS->LocateHandleBuffer(ByProtocol,&mPad2UsbConfigGuid,NULL,&N,&Published);
 if(!EFI_ERROR(S))for(UINTN I=0;I<N;++I){UINT64 *Q=NULL;
  if(!EFI_ERROR(gBS->HandleProtocol(Published[I],&mPad2UsbConfigGuid,(VOID **)&Q))&&Q==(UINT64 *)(Base+0x14420)&&
     ((UINT32 *)Q)[34]==0&&((UINT32 *)Q)[35]==1)mPad2UsbHostController=Published[I];}
 if(Published)FreePool(Published);
 if(!mPad2UsbHostController)Pad2Stop(L"USB host client publication",EFI_COMPROMISED_DATA);
 mPad2UsbHostStage=9;
 EFI_HANDLE Drivers[]={Pci,Host,Bus,Mass,NULL};
 S=gBS->ConnectController(mPad2UsbHostController,Drivers,NULL,TRUE);
 Pad2UsbHostReport(L"Connect host and storage",S);
 if(EFI_ERROR(S)&&S!=EFI_NOT_FOUND)Pad2Stop(L"Connect USB host and storage",S);
 EFI_GUID HostGuid=EFI_USB2_HC_PROTOCOL_GUID;EFI_HANDLE *Controllers=NULL;N=0;
 S=gBS->LocateHandleBuffer(ByProtocol,&HostGuid,NULL,&N,&Controllers);
 if(Controllers)FreePool(Controllers);
 if(EFI_ERROR(S)||!N)Pad2Stop(L"USB host controller unavailable",EFI_ERROR(S)?S:EFI_NOT_FOUND);
 mPad2UsbHostActive=TRUE;
#ifdef PAD2_USB_FIRMWARE
 S=Pad2UsbArmHandoff(Pad2UsbPowerCleanup,NULL);if(S!=EFI_SUCCESS)Pad2Stop(L"Arm checked USB OS handoff",S);
#ifdef PAD2_STOCK_UFS
 mPad2UsbPlugArmed=TRUE; /* host up and OS-exit cleanup armed: hot-plug may power drives */
#endif
#endif
 /* Standard USB bus timers enumerate insertion; finite settle interval. No
  * re-running native startup on rescan or failed initialization. */
 for(UINTN I=0;I<40;++I)gBS->Stall(50000);
 mPad2UsbHostStage=10;Pad2UsbHostReport(L"Host ready; scanning removable EFI files",EFI_SUCCESS);
 return EFI_SUCCESS;
}

#ifdef PAD2_USB_FIRMWARE
#include "Pad2UsbHostQuiesce.h"
#include "Pad2UsbPortAuditUi.h"
#endif

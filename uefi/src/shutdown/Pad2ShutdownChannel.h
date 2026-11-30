/* Explicit terminal shutdown path only. The GLink image is inert data during
 * boot/menu/OS launch; never add it to DXE dispatch or the APRIORI list. */
#include "Pad2ShutdownChannelImage.h"
#ifdef PAD2_SHUTDOWN_REPORT_RVA
STATIC VOID Pad2ExplainChannelFailure(EFI_HANDLE Image) {
 EFI_LOADED_IMAGE_PROTOCOL *Loaded=NULL;
 EFI_STATUS Status=gBS->HandleProtocol(Image,&gEfiLoadedImageProtocolGuid,(VOID **)&Loaded);
 if(EFI_ERROR(Status) || !Loaded || !Loaded->ImageBase ||
    Loaded->ImageSize<PAD2_SHUTDOWN_REPORT_RVA+64)return;
 UINT64 R[8];CHAR16 Text[192];
 CopyMem(R,(UINT8 *)Loaded->ImageBase+PAD2_SHUTDOWN_REPORT_RVA,sizeof(R));
 if(R[0]!=0x50414432474c3031ULL && R[0]!=0x50414432474c3032ULL && R[0]!=0x50414432474c3033ULL)return;
 CHAR16 *Step=R[1]==5?L"Register link callback":R[1]==6?L"Wait for charging link":
              R[1]==7?L"Open PMIC channel":R[1]==8?L"Wait for PMIC channel":L"Transport initialization";
 UnicodeSPrint(Text,sizeof(Text),L"Connection step: %s\r\n",Step);Pad2Message(Text);
 UnicodeSPrint(Text,sizeof(Text),L"Native result: %d; transport status: %r\r\n",(INT32)R[4],(EFI_STATUS)R[3]);Pad2Message(Text);
 UnicodeSPrint(Text,sizeof(Text),L"Link polls: %u/1000; channel polls: %u/1000; link state: %d\r\n",(UINT32)R[5],(UINT32)R[6],(INT32)R[7]);Pad2Message(Text);
 if(R[0]>=0x50414432474c3032ULL && Loaded->ImageSize>=PAD2_SHUTDOWN_REPORT_RVA+192) {
  UINT64 D[24];
  CopyMem(D,(UINT8 *)Loaded->ImageBase+PAD2_SHUTDOWN_REPORT_RVA,sizeof(D));
  UnicodeSPrint(Text,sizeof(Text),L"FIFO polls: %u; inner result: %d\r\n",(UINT32)D[8],(INT32)D[9]);Pad2Message(Text);
  for(UINTN I=10;I<=16;I+=6) {
   UnicodeSPrint(Text,sizeof(Text),L"%s: core %u; RX bytes %u\r\n",I==10?L"Initial":L"Latest",(UINT32)D[I],(UINT32)D[I+1]);Pad2Message(Text);
   UnicodeSPrint(Text,sizeof(Text),L"TX read/write %u/%u; RX read/write %u/%u\r\n",(UINT32)D[I+2],(UINT32)D[I+3],(UINT32)D[I+4],(UINT32)D[I+5]);Pad2Message(Text);
  }
 }
 if(R[0]==0x50414432474c3033ULL && Loaded->ImageSize>=PAD2_SHUTDOWN_REPORT_RVA+256) {
  UINT64 D[32];CopyMem(D,(UINT8 *)Loaded->ImageBase+PAD2_SHUTDOWN_REPORT_RVA,sizeof(D));
  UnicodeSPrint(Text,sizeof(Text),L"Receive lookups: %u; status: %r\r\n",(UINT32)D[22],(EFI_STATUS)D[23]);Pad2Message(Text);
  UnicodeSPrint(Text,sizeof(Text),L"Returned bytes: %u; buffer present: %u\r\n",(UINT32)D[24],(UINT32)D[25]);Pad2Message(Text);
  UnicodeSPrint(Text,sizeof(Text),L"Host/item: %u/%u; flags: %x -> %x\r\n",(UINT32)D[26],(UINT32)D[27],(UINT32)D[28],(UINT32)D[29]);Pad2Message(Text);
 }
}
#endif
#ifdef PAD2_USB_FIRMWARE
STATIC EFI_HANDLE mPad2UsbChannelImage;
#endif
STATIC VOID Pad2OpenShutdownChannel(UINT64 *Pmic) {
 EFI_GUID Guid={0x3bfcf64d,0x00cd,0x41cb,{0xbe,0xa5,0xa7,0x6c,0x3a,0x24,0x3d,0xed}};
 EFI_HANDLE Image=NULL;
 VOID *Existing=NULL;
 EFI_STATUS Status=gBS->LocateProtocol(&Guid,NULL,&Existing);
 // An existing unqualified transport must never be mistaken for our restricted one.
 if(Status!=EFI_NOT_FOUND)Pad2Stop(L"Unexpected existing charging transport",EFI_ACCESS_DENIED);
 Pad2Message(L"Opening the charging connection...\r\n");
 Status=gBS->LoadImage(FALSE,gImageHandle,NULL,(VOID *)Pad2ShutdownChannelImage,
                      sizeof(Pad2ShutdownChannelImage),&Image);
 if(EFI_ERROR(Status))Pad2Stop(L"Load charging transport",Status);
#ifdef PAD2_USB_FIRMWARE
 mPad2UsbChannelImage=Image;
#endif
 Status=gBS->StartImage(Image,NULL,NULL);
 if(EFI_ERROR(Status))Pad2Stop(L"Start charging transport; reset required",Status);
 if(!Pmic[8])Pad2Stop(L"Charging channel initializer missing",EFI_UNSUPPORTED);
 // Hash-pinned PMIC driver has finite link/open waits. Error is terminal;
 // never unload a partially started transport or return to OS selection.
 Status=((EFI_STATUS (EFIAPI *)(VOID))(UINTN)Pmic[8])();
 if(Status!=EFI_SUCCESS) {
#ifdef PAD2_SHUTDOWN_REPORT_RVA
  Pad2ExplainChannelFailure(Image);
#endif
  Pad2Stop(L"Open charging channel; reset required",Status);
 }
}

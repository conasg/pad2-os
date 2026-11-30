/* Explicit USB session only. Inert on the normal Android/Linux menu path.
 * Source and native offsets are build-pinned; all firmware/PMIC startup uses
 * the qualified v42 guards. Any partial hardware failure stops for reset. */
#include "Pad2UsbPowerNativeOffsets.h"
#include "Pad2UsbPowerTypes.h"
#include "Pad2ShutdownChannel.h"
#include "Pad2FirmwarePreflight.h"
#ifdef PAD2_DSP_STOP_HANDSHAKE
#include "Pad2DspStop.h"
#endif
#include "Pad2UsbPilStop.h"
#include "Pad2UsbOsRestore.h"
#include "Pad2UsbHandoff.h"
#include "Pad2UsbPowerSession.h"
STATIC EFI_STATUS Pad2UsbPowerFind(VOID) {
 EFI_GUID G[]={
  {0x7429eb07,0xf2e3,0x4a6b,{0xaa,0x96,0xc9,0x09,0xcd,0x95,0x6e,0xf7}},
  {0x1f4f1da3,0x4d8d,0x4894,{0xba,0x2a,0x13,0xd3,0x20,0x7f,0x97,0x39}},
  {0x36fe27e1,0x33e9,0x45ad,{0x98,0xda,0xc8,0x84,0x38,0xca,0x88,0x16}},
  {0x77ed108d,0x8524,0x4b8b,{0x9d,0x2e,0x34,0x98,0x7a,0xec,0xb9,0xc1}}};
 UINT64 **P[]={&mPad2UsbPower.Pmic,&mPad2UsbPower.Pil,&mPad2UsbPower.Proxy,&mPad2UsbPower.Scm};
 for(UINTN I=0;I<4;++I){EFI_STATUS S=gBS->LocateProtocol(&G[I],NULL,(VOID **)P[I]);if(S!=EFI_SUCCESS||!*P[I])return EFI_UNSUPPORTED;}
 EFI_HANDLE *H=NULL;UINTN N=0,Found[4]={0};EFI_STATUS S=gBS->LocateHandleBuffer(ByProtocol,&gEfiLoadedImageProtocolGuid,NULL,&N,&H);
 if(S!=EFI_SUCCESS)return S;
 for(UINTN I=0;I<N;++I){EFI_LOADED_IMAGE_PROTOCOL *L=NULL;
  if(gBS->HandleProtocol(H[I],&gEfiLoadedImageProtocolGuid,(VOID **)&L)!=EFI_SUCCESS||!L||!L->ImageBase)continue;
  UINT8 *B=L->ImageBase;UINTN Base=(UINTN)B;
  if(L->ImageSize==PAD2_USB_PMIC_IMAGE_BYTES&&mPad2UsbPower.Pmic==(UINT64 *)(B+0xb0b8)&&mPad2UsbPower.Pmic[0]==0x10009&&mPad2UsbPower.Pmic[8]==Base+0x1bb0){mPad2UsbPower.PmicBase=B;Found[0]++;}
  if(L->ImageSize>=0x1d2a8&&mPad2UsbPower.Pil==(UINT64 *)(B+0x181a8)&&mPad2UsbPower.Pil[0]==0x10005&&mPad2UsbPower.Pil[2]==Base+0x1774&&mPad2UsbPower.Pil[4]==Base+0x17b4){mPad2UsbPower.PilBase=B;mPad2UsbPower.PilBytes=L->ImageSize;Found[1]++;}
  if(L->ImageSize==PAD2_USB_PROXY_IMAGE_BYTES&&mPad2UsbPower.Proxy==(UINT64 *)(B+0x81b0)&&mPad2UsbPower.Proxy[0]==0x10000&&mPad2UsbPower.Proxy[1]==Base+0x1858){mPad2UsbPower.ProxyBase=B;mPad2UsbPower.ProxyBytes=L->ImageSize;Found[2]++;}
  if(L->ImageSize>=0xb5a8&&mPad2UsbPower.Scm==(UINT64 *)(B+0xb100)&&mPad2UsbPower.Scm[0]==0x50002&&mPad2UsbPower.Scm[7]==Base+0x2410){mPad2UsbPower.ScmBase=B;mPad2UsbPower.ScmBytes=L->ImageSize;Found[3]++;}
 }
 FreePool(H);for(UINTN I=0;I<4;++I)if(Found[I]!=1)return EFI_UNSUPPORTED;
 UINT32 Word=0;CopyMem(&Word,mPad2UsbPower.PmicBase+0x26b0,4);if(Word!=PAD2_USB_PMIC_RX_BRANCH)return EFI_COMPROMISED_DATA;
 for(UINTN I=0;I<ARRAY_SIZE(mPad2UsbProxyPatches);++I){CopyMem(&Word,mPad2UsbPower.ProxyBase+mPad2UsbProxyPatches[I][0],4);if(Word!=mPad2UsbProxyPatches[I][1])return EFI_COMPROMISED_DATA;}
 return EFI_SUCCESS;
}
STATIC VOID Pad2UsbNativeReleaseExplain(VOID);
STATIC VOID Pad2UsbPowerExplain(VOID) {
 Pad2UsbNativeReleaseExplain();
 CHAR16 Text[192];
 if(mPad2UsbPower.Check){UnicodeSPrint(Text,sizeof(Text),L"USB operation: %s\r\n",mPad2UsbPower.Check);Pad2Message(Text);}
#ifdef PAD2_USB_PMIC_SUBMIT_DIAGNOSTICS_RVA
 if(mPad2UsbPower.PmicBase){UINT64 D[8]={0};
  EFI_STATUS S=((EFI_STATUS(EFIAPI *)(UINT64 *))(UINTN)(mPad2UsbPower.PmicBase+PAD2_USB_PMIC_SUBMIT_DIAGNOSTICS_RVA))(D);
  if(S==EFI_SUCCESS&&D[0]==0x5041443255505331ULL){
   UnicodeSPrint(Text,sizeof(Text),L"Property submission: attempts %lu; no buffer %lu; wait polls %lu\r\n",D[1],D[2],D[3]);Pad2Message(Text);
   UnicodeSPrint(Text,sizeof(Text),L"Accepted %u; submission %r; first/last native %d/%d\r\n",(UINT32)D[4],(EFI_STATUS)D[5],(INT32)D[6],(INT32)D[7]);Pad2Message(Text);
  }else Pad2Message(L"Property submission report unavailable.\r\n");
 }
#endif
 if(mPad2UsbPower.PmicBase){UINT64 D[20]={0};
  EFI_STATUS S=((EFI_STATUS(EFIAPI *)(UINT64 *))(UINTN)(mPad2UsbPower.PmicBase+PAD2_USB_PMIC_DIAGNOSTICS_RVA))(D);
  if(S==EFI_SUCCESS&&D[0]==0x5041443255503033ULL){
   UnicodeSPrint(Text,sizeof(Text),L"Charging opcode 0x%x property %u; remote %d; value %u\r\n",(UINT32)D[1],(UINT32)D[2],(INT32)D[3],(UINT32)D[4]);Pad2Message(Text);
   UnicodeSPrint(Text,sizeof(Text),L"Transport: %r; native %d; phase %u; polls %u\r\n",(EFI_STATUS)D[8],(INT32)D[9],(UINT32)D[10],(UINT32)D[11]);Pad2Message(Text);
   UnicodeSPrint(Text,sizeof(Text),L"USB source known/requested %u/%u; flags %x\r\n",(UINT32)D[6],(UINT32)D[7],(UINT32)D[5]);Pad2Message(Text);
   UnicodeSPrint(Text,sizeof(Text),L"Last RX: %lu bytes; owner %x; type %u; opcode %x\r\n",D[12],(UINT32)D[13],(UINT32)D[14],(UINT32)D[15]);Pad2Message(Text);
   UnicodeSPrint(Text,sizeof(Text),L"RX words 3/4/5: %x %x %x; handling %u\r\n",(UINT32)D[16],(UINT32)D[17],(UINT32)D[18],(UINT32)D[19]);Pad2Message(Text);
  }
 }
 if(mPad2UsbPilCheck){UnicodeSPrint(Text,sizeof(Text),L"Cleanup check: %s\r\n",mPad2UsbPilCheck);Pad2Message(Text);
  UnicodeSPrint(Text,sizeof(Text),L"Secure result: %lx %lx %lx %lx; config difference %lu\r\n",mPad2UsbPilSecureResult[0],mPad2UsbPilSecureResult[1],mPad2UsbPilSecureResult[2],mPad2UsbPilSecureResult[3],mPad2UsbPilMismatch);Pad2Message(Text);}
#ifdef PAD2_SHUTDOWN_REPORT_RVA
 if(mPad2UsbChannelImage)Pad2ExplainChannelFailure(mPad2UsbChannelImage);
#endif
}
STATIC VOID Pad2UsbPowerRequire(CONST CHAR16 *Check,EFI_STATUS S) {
 mPad2UsbPower.Check=Check;
 if(S!=EFI_SUCCESS){
#ifdef PAD2_STOCK_UFS
  /* The daily menu hides USB progress behind a spinner; show the evidence now. */
  mPad2Quiet=FALSE;mPad2Handoff=FALSE;Pad2DiagnosticScreen(); /* show the evidence even mid-handoff */
#endif
#ifdef PAD2_DSP_STOP_HANDSHAKE
  if(mPad2DspStop.Status!=EFI_SUCCESS){
   /* Preserve the setup/phase evidence instead of scrolling it away with
    * unrelated charging diagnostics. All rows fit one console screen. */
   Pad2DiagnosticScreen();Pad2DspExplain();
   Pad2Stop(L"Orderly DSP stop; reset required",EFI_ERROR(S)?S:EFI_DEVICE_ERROR);
  }
#endif
  Pad2UsbPowerExplain();Pad2Stop((CHAR16 *)Check,EFI_ERROR(S)?S:EFI_DEVICE_ERROR);
 }
}
STATIC EFI_STATUS Pad2UsbPowerRequest(PAD2_UP_PROPERTY Property,BOOLEAN Set,UINT32 Value,UINT32 *Result) {
 return ((EFI_STATUS(EFIAPI *)(UINT32,UINT32,UINT32,UINT32,UINT32 *,UINT32))(UINTN)(mPad2UsbPower.PmicBase+PAD2_USB_PMIC_REQUEST_RVA))
  (Pad2UpLegacy,Property,Set,Value,Result,Set?1:0);
}
STATIC EFI_STATUS Pad2UsbPowerSource(UINT32 *Known,UINT32 *Requested) {
 return ((EFI_STATUS(EFIAPI *)(UINT32 *,UINT32 *))(UINTN)(mPad2UsbPower.PmicBase+PAD2_USB_PMIC_SOURCE_RVA))(Known,Requested);
}
STATIC EFI_STATUS Pad2UsbPowerProxyArm(VOID) {
 return ((EFI_STATUS(EFIAPI *)(VOID))(UINTN)(mPad2UsbPower.ProxyBase+PAD2_USB_PROXY_ARM_RVA))();
}
STATIC EFI_STATUS Pad2UsbPowerProxyStatus(VOID) {
 return ((EFI_STATUS(EFIAPI *)(VOID))(UINTN)(mPad2UsbPower.ProxyBase+PAD2_USB_PROXY_STATUS_RVA))();
}
STATIC VOID Pad2UsbPowerFirmwareStart(VOID) {Pad2FirmwarePreflight();}
STATIC EFI_STATUS Pad2UsbPowerChannelClose(VOID) {
 return ((EFI_STATUS(EFIAPI *)(VOID))(UINTN)(mPad2UsbPower.PmicBase+PAD2_USB_PMIC_CLOSE_RVA))();
}
STATIC EFI_STATUS Pad2UsbPowerFirmwareStop(VOID) {
 return Pad2UsbPilStop(mPad2UsbPower.Pil,mPad2UsbPower.PilBase,mPad2UsbPower.PilBytes,mPad2FwLoader.Config[1],mPad2UsbPower.Scm,mPad2UsbPower.ScmBase,mPad2UsbPower.ScmBytes,mPad2UsbPower.Proxy,mPad2UsbPower.ProxyBase,mPad2UsbPower.ProxyBytes);
}
STATIC EFI_STATUS Pad2UsbPowerOsRestore(UINTN *Step) {
 return Pad2UsbRestoreOs(mPad2FwLoader.Sdam,mPad2FwLoader.Charger,TRUE,TRUE,Step);
}

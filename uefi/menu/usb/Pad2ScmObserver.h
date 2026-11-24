#ifndef PAD2_SCM_OBSERVER_H
#define PAD2_SCM_OBSERVER_H
#ifdef PAD2_USB_SCM_ARM_RVA
/* Optional, exact-image RAM diagnostic. No protocol hook or secure call is
 * replaced here. The observer only surrounds the native SMC instruction. */
#include <Protocol/GraphicsOutput.h>
#ifndef PAD2_SCM_OBSERVER_ARM
#define PAD2_SCM_OBSERVER_ARM(B,F,N,S,H,X,Y) ((EFI_STATUS(EFIAPI *)(UINTN,UINT64,UINT32,UINT32,UINT32,UINT32))(UINTN)((B)+PAD2_USB_SCM_ARM_RVA))((F),(N),(S),(H),(X),(Y))
#define PAD2_SCM_OBSERVER_SNAPSHOT(B,D) ((EFI_STATUS(EFIAPI *)(UINT64 *))(UINTN)((B)+PAD2_USB_SCM_SNAPSHOT_RVA))((D))
#define PAD2_SCM_OBSERVER_DISARM(B) ((EFI_STATUS(EFIAPI *)(VOID))(UINTN)((B)+PAD2_USB_SCM_DISARM_RVA))()
#endif
STATIC EFI_STATUS Pad2ScmObserverBegin(UINT8 *Base,UINTN Bytes) {
 if(!Base||Bytes!=PAD2_USB_SCM_IMAGE_BYTES)return EFI_UNSUPPORTED;
 UINT32 Branch=0;UINT64 Services=0;CopyMem(&Branch,Base+0x6fcc,4);CopyMem(&Services,Base+0xb5a0,8);
 if(Branch!=PAD2_USB_SCM_BRANCH||Services!=(UINTN)gBS)return EFI_COMPROMISED_DATA;
 EFI_GRAPHICS_OUTPUT_PROTOCOL *G=NULL;EFI_STATUS S=gBS->LocateProtocol(&gEfiGraphicsOutputProtocolGuid,NULL,(VOID **)&G);
 if(S!=EFI_SUCCESS||!G||!G->Mode||!G->Mode->Info||G->Mode->SizeOfInfo<sizeof(*G->Mode->Info))return EFI_UNSUPPORTED;
 EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *I=G->Mode->Info;
 if(G->Mode->FrameBufferBase!=0xd5100000ULL||I->HorizontalResolution!=3000||I->VerticalResolution!=2120||I->PixelsPerScanLine!=3000||
    (I->PixelFormat!=PixelRedGreenBlueReserved8BitPerColor&&I->PixelFormat!=PixelBlueGreenRedReserved8BitPerColor)||
    G->Mode->FrameBufferSize<3000u*2120u*4u)return EFI_UNSUPPORTED;
 return PAD2_SCM_OBSERVER_ARM(Base,(UINTN)G->Mode->FrameBufferBase,G->Mode->FrameBufferSize,I->PixelsPerScanLine,I->VerticalResolution,64,192);
}
STATIC EFI_STATUS Pad2ScmObserverEnd(UINT8 *Base) {
 UINT64 D[21]={0};EFI_STATUS S=PAD2_SCM_OBSERVER_SNAPSHOT(Base,D);
 EFI_STATUS Close=PAD2_SCM_OBSERVER_DISARM(Base);
 if(S!=EFI_SUCCESS)return S;if(Close!=EFI_SUCCESS)return Close;
 CHAR16 Text[192];UnicodeSPrint(Text,sizeof(Text),L"Secure monitor entries %lu; returns %lu; last X0 %lx\r\n",D[3],D[4],D[5]);Pad2Message(Text);
 if(D[0]!=0x5041443253434d32ULL||D[1]!=1||D[2]!=1||!D[3]||D[3]!=D[4]||D[6]!=0x42000206||D[7]!=1||D[8]!=1||D[9]!=2||D[10]||D[20]>1||(INT32)(UINT32)D[5]>0)return EFI_COMPROMISED_DATA;
 return EFI_SUCCESS;
}
#endif
#endif

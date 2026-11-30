#ifndef PAD2_USB_NATIVE_RELEASE_H
#define PAD2_USB_NATIVE_RELEASE_H
/* Exact UsbConfig5440 order, with qualified ownership and returned statuses.
 * Do not invoke the native clump: its FreePool wrapper ASSERTs and it ignores
 * core/IOMMU results. All role/exit events have already closed, host stopped,
 * DMA mappings drained, and owned interfaces unpublished before this call. */
#ifndef PAD2_USB_CORE_EXIT_CALL
#define PAD2_USB_CORE_EXIT_CALL(C) ((EFI_STATUS(EFIAPI *)(VOID *,BOOLEAN))(UINTN)((UINT64 *)(C))[12])((C),TRUE)
#endif
/* UsbConfig init43BC attaches ARID 0x03000000 (not just its low 16 bits).
 * HAL matches client properties by low16 but the owned device list by full32.
 * Passing zero falsely succeeds without removing the list entry or stream. */
#ifndef PAD2_USB_DOMAIN_DETACH_CALL
#define PAD2_USB_DOMAIN_DETACH_CALL(T,D,B) ((UINT32(EFIAPI *)(UINTN,CONST CHAR8 *,UINT32,UINT32))(UINTN)(T)[3])((D),(CONST CHAR8 *)(B)+0x10d53,0x03000000U,0)
#endif
#ifndef PAD2_USB_DOMAIN_DESTROY_CALL
#define PAD2_USB_DOMAIN_DESTROY_CALL(T,D) ((UINT32(EFIAPI *)(UINTN))(UINTN)(T)[1])((D))
#endif
#ifndef PAD2_USB_IOMMU_IDENTITY
STATIC EFI_STATUS Pad2UsbIommuIdentity(UINT64 *Api){
 EFI_HANDLE *H=NULL;UINTN N=0,Found=0;
 EFI_STATUS S=gBS->LocateHandleBuffer(ByProtocol,&gEfiLoadedImageProtocolGuid,NULL,&N,&H);if(S!=EFI_SUCCESS)return S;
 for(UINTN I=0;I<N;++I){EFI_LOADED_IMAGE_PROTOCOL *L=NULL;
  if(gBS->HandleProtocol(H[I],&gEfiLoadedImageProtocolGuid,(VOID **)&L)!=EFI_SUCCESS||!L||!L->ImageBase||L->ImageSize!=0x23000)continue;
  UINTN Base=(UINTN)L->ImageBase;
  if((UINTN)Api==Base+0xb0d0&&Api[0]==Base+0x15e8&&Api[1]==Base+0x1644&&Api[2]==Base+0x16e8&&Api[3]==Base+0x1cdc)Found++;
 }
 FreePool(H);return Found==1?EFI_SUCCESS:EFI_UNSUPPORTED;
}
#define PAD2_USB_IOMMU_IDENTITY(T) Pad2UsbIommuIdentity(T)
#endif
STATIC CONST CHAR16 *mPad2UsbReleaseCheck;
STATIC UINT32 mPad2UsbReleaseResult;
STATIC VOID Pad2UsbNativeReleaseExplain(VOID){
 if(mPad2UsbReleaseCheck){CHAR16 Text[192];UnicodeSPrint(Text,sizeof(Text),L"Native release check: %s; HAL result %u\r\n",mPad2UsbReleaseCheck,mPad2UsbReleaseResult);Pad2Message(Text);}
}
STATIC EFI_STATUS Pad2UsbNativeReleaseChecked(UINT8 *B){
 UINT64 Core=0,Port=0,Services=0,Domain=0,Table=0;UINT8 Initialized=B[0x148b8],Attached=B[0x148b9];
 CopyMem(&Core,B+0x14410,8);CopyMem(&Port,B+0x14418,8);CopyMem(&Services,B+0x14820,8);
 CopyMem(&Domain,B+0x148b0,8);CopyMem(&Table,B+0x148a8,8);
 mPad2UsbReleaseCheck=L"Current boot services and native object ownership";mPad2UsbReleaseResult=0;
 if(Services!=(UINTN)gBS||!Core||!Port||Initialized>1||Attached>1||(!Initialized&&(Attached||Domain)))return EFI_COMPROMISED_DATA;
 EFI_STATUS S=Pad2OsRange((VOID *)(UINTN)Core,200,8,FALSE);if(S!=EFI_SUCCESS)return S;
 S=Pad2OsRange((VOID *)(UINTN)Port,32,8,FALSE);if(S!=EFI_SUCCESS)return S;
 if(Core<Port+32&&Port<Core+200)return EFI_COMPROMISED_DATA;
 if(((UINT64 *)(UINTN)Core)[12]!=(UINTN)B+0xa250)return EFI_UNSUPPORTED;
 UINT64 *Api=(VOID *)(UINTN)Table;
 if(Initialized&&(!Domain||!Table||(Table&7)))return EFI_COMPROMISED_DATA;
 if(Initialized){
  mPad2UsbReleaseCheck=L"Exact native HAL IOMMU ABI";S=PAD2_USB_IOMMU_IDENTITY(Api);if(S!=EFI_SUCCESS)return S;
  mPad2UsbReleaseCheck=L"Native IOMMU API memory bounds";S=Pad2OsRange((VOID *)(UINTN)Table,32,8,TRUE);if(S!=EFI_SUCCESS)return S;
  if(!Api[1]||(Api[1]&3)||(Attached&&(!Api[3]||(Api[3]&3))))return EFI_COMPROMISED_DATA;
  mPad2UsbReleaseCheck=L"Owned IOMMU domain memory";S=Pad2OsRange((VOID *)(UINTN)Domain,64,8,FALSE);if(S!=EFI_SUCCESS)return S;
 }

 mPad2UsbReleaseCheck=L"Native core exit hook";Pad2Message(L"USB cleanup: entering native core exit hook...\r\n");
 S=PAD2_USB_CORE_EXIT_CALL((VOID *)(UINTN)Core);Pad2UsbHostReport(L"Native core exit hook returned",S);if(S!=EFI_SUCCESS)return S;
 mPad2UsbReleaseCheck=L"Free native core object";Pad2Message(L"USB cleanup: freeing native core object...\r\n");
 S=gBS->FreePool((VOID *)(UINTN)Core);Pad2UsbHostReport(L"Native core object free returned",S);if(S!=EFI_SUCCESS)return S;
 UINT64 Zero=0;CopyMem(B+0x14410,&Zero,8);
 mPad2UsbReleaseCheck=L"Free native port object";Pad2Message(L"USB cleanup: freeing native port object...\r\n");
 S=gBS->FreePool((VOID *)(UINTN)Port);Pad2UsbHostReport(L"Native port object free returned",S);if(S!=EFI_SUCCESS)return S;
 CopyMem(B+0x14418,&Zero,8);
 if(Initialized){
  if(Attached){mPad2UsbReleaseCheck=L"Detach owned USB0 IOMMU domain";Pad2Message(L"USB cleanup: detaching owned USB0 IOMMU domain...\r\n");
   mPad2UsbReleaseResult=PAD2_USB_DOMAIN_DETACH_CALL(Api,(UINTN)Domain,B);
   S=mPad2UsbReleaseResult?EFI_DEVICE_ERROR:EFI_SUCCESS;Pad2UsbHostReport(L"USB0 IOMMU detach returned",S);if(S!=EFI_SUCCESS)return S;B[0x148b9]=0;
  }
  mPad2UsbReleaseCheck=L"Destroy owned IOMMU domain";Pad2Message(L"USB cleanup: destroying owned IOMMU domain...\r\n");
  mPad2UsbReleaseResult=PAD2_USB_DOMAIN_DESTROY_CALL(Api,(UINTN)Domain);
  S=mPad2UsbReleaseResult?EFI_DEVICE_ERROR:EFI_SUCCESS;Pad2UsbHostReport(L"IOMMU domain destroy returned",S);if(S!=EFI_SUCCESS)return S;
  CopyMem(B+0x148b0,&Zero,8);B[0x148b8]=0;
 }
 mPad2UsbReleaseCheck=L"Native object/domain release complete";return EFI_SUCCESS;
}
#endif

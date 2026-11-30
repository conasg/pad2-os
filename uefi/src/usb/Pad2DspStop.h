#ifndef PAD2_DSP_STOP_H
#define PAD2_DSP_STOP_H
#include "Pad2DspNativePins.h"
#include "Pad2DspIpcRoute.h"
/* The existing restricted GLink session already owns an initialized IPCC
 * handle. Never call IPCC init here: it would register another interrupt. */
STATIC UINT64 *mPad2DspSmem,*mPad2DspIpc;
STATIC UINT8 *mPad2DspGlinkBase,*mPad2DspIpcBase;
STATIC UINTN mPad2DspRangeType,mPad2DspRangeBytes;STATIC UINT64 mPad2DspRangeAttrs;
STATIC EFI_STATUS mPad2DspTransportStatus;
STATIC CONST CHAR16 *mPad2DspSetup=L"Not started";
STATIC INT32 mPad2DspNativeStatus;
STATIC UINT64 mPad2DspIpcExpected,mPad2DspIpcActual;
STATIC UINT32 mPad2DspIpcLocal,mPad2DspIpcIndex;
STATIC volatile UINT32 *mPad2DspQualified[2];STATIC UINTN mPad2DspQualifiedBytes[2];STATIC BOOLEAN mPad2DspQualifiedWrite[2];
STATIC EFI_STATUS Pad2DspRange(VOID *P,UINTN Bytes,BOOLEAN Write){
 UINTN Start=(UINTN)P;
 if(!Start||(Start&3)||Bytes<20||Bytes>4096||Start>MAX_UINTN-Bytes)return EFI_COMPROMISED_DATA;
 for(UINTN I=0;I<2;++I)if(mPad2DspQualified[I]==P&&mPad2DspQualifiedBytes[I]==Bytes&&(!Write||mPad2DspQualifiedWrite[I]))return EFI_SUCCESS;
 UINTN Size=0,Key=0,Stride=0;UINT32 Version=0;EFI_MEMORY_DESCRIPTOR *Map=NULL;
 EFI_STATUS S=gBS->GetMemoryMap(&Size,NULL,&Key,&Stride,&Version);
 if(S!=EFI_BUFFER_TOO_SMALL||!Size||Stride<sizeof(*Map)||Size>1024*1024)return EFI_COMPROMISED_DATA;
 UINTN Capacity=Size+Stride*32;S=gBS->AllocatePool(EfiBootServicesData,Capacity,(VOID **)&Map);
 if(S!=EFI_SUCCESS||!Map)return EFI_OUT_OF_RESOURCES;
 Size=Capacity;S=gBS->GetMemoryMap(&Size,Map,&Key,&Stride,&Version);
 if(S==EFI_SUCCESS){
  S=EFI_ACCESS_DENIED;
  if(Size>Capacity||Stride<sizeof(*Map)||Size%Stride)S=EFI_COMPROMISED_DATA;
  else for(UINTN At=0;At<Size;At+=Stride){EFI_MEMORY_DESCRIPTOR *D=(VOID *)((UINT8 *)Map+At);
   if(!D->NumberOfPages||D->NumberOfPages>(MAX_UINT64-D->PhysicalStart)/4096)continue;
   UINT64 End=D->PhysicalStart+D->NumberOfPages*4096;
   if(Start<D->PhysicalStart||Start>=End||Bytes>End-Start)continue;
   mPad2DspRangeType=D->Type;mPad2DspRangeAttrs=D->Attribute;mPad2DspRangeBytes=Bytes;
   if((D->Type==EfiReservedMemoryType||D->Type==EfiMemoryMappedIO)&&
      !(D->Attribute&(EFI_MEMORY_RP|EFI_MEMORY_WB|EFI_MEMORY_WT))&&
      (D->Attribute&(EFI_MEMORY_UC|EFI_MEMORY_WC))&&(!Write||!(D->Attribute&EFI_MEMORY_RO)))S=EFI_SUCCESS;
   break;
  }
 }
 FreePool(Map);
 if(S==EFI_SUCCESS)for(UINTN I=0;I<2;++I)if(!mPad2DspQualified[I]){mPad2DspQualified[I]=P;mPad2DspQualifiedBytes[I]=Bytes;mPad2DspQualifiedWrite[I]=Write;break;}
 return S;
}
STATIC EFI_STATUS Pad2DspLookup(UINT32 Item,volatile UINT32 **P,UINTN *Bytes){
 *P=NULL;*Bytes=0;if(Item!=429&&Item!=443)return EFI_INVALID_PARAMETER;
 UINT64 Q[4]={2|((UINT64)Item<<32),0,0,0};
 EFI_STATUS S=((EFI_STATUS(EFIAPI *)(VOID *))(UINTN)mPad2DspSmem[4])(Q);mPad2DspTransportStatus=S;
 if(S!=EFI_SUCCESS){if(Q[2])return EFI_COMPROMISED_DATA;return S;}
 if((UINT32)Q[0]!=2||(UINT32)(Q[0]>>32)!=Item||(Q[1]>>32)||(Q[3]>>32))return EFI_COMPROMISED_DATA;
 S=Pad2DspRange((VOID *)(UINTN)Q[2],(UINT32)Q[1],Item==429);if(S!=EFI_SUCCESS)return S;
 *P=(VOID *)(UINTN)Q[2];*Bytes=(UINT32)Q[1];return EFI_SUCCESS;
}
STATIC EFI_STATUS Pad2DspAllocate(volatile UINT32 **P,UINTN *Bytes){
 *P=NULL;*Bytes=0;UINT64 Q[4]={2|((UINT64)429<<32),340,0,0x40000000};
 /* Partition-only disables native legacy fallback, which can turn an
  * existing-allocation error into success. Query searched both first. */
 EFI_STATUS S=((EFI_STATUS(EFIAPI *)(VOID *))(UINTN)mPad2DspSmem[3])(Q);mPad2DspTransportStatus=S;
 if(S!=EFI_SUCCESS)return S;
 if((UINT32)Q[0]!=2||(UINT32)(Q[0]>>32)!=429||(Q[1]>>32)||(Q[3]>>32)||!(Q[3]&0x40000000))return EFI_COMPROMISED_DATA;
 S=Pad2DspRange((VOID *)(UINTN)Q[2],(UINT32)Q[1],TRUE);if(S!=EFI_SUCCESS)return S;
 volatile UINT32 *Check=NULL;UINTN Count=0;S=Pad2DspLookup(429,&Check,&Count);
 if(S!=EFI_SUCCESS||Check!=(VOID *)(UINTN)Q[2]||Count!=(UINT32)Q[1])return EFI_COMPROMISED_DATA;
 *P=Check;*Bytes=Count;return EFI_SUCCESS;
}
STATIC EFI_STATUS Pad2DspSignal(VOID){
 mPad2DspSetup=L"Validate cached IPC handle";
 UINT64 Context=0,Cached=0;
 CopyMem(&Context,mPad2DspGlinkBase+0xd5b0,8);CopyMem(&Cached,mPad2DspGlinkBase+0xd5b8,8);
 if(Cached!=(UINTN)mPad2DspIpc||!Context||Context&7)return EFI_COMPROMISED_DATA;
 EFI_STATUS S=Pad2OsRange((VOID *)(UINTN)Context,32,8,FALSE);if(S!=EFI_SUCCESS)return S;
 UINT64 Config=0;CopyMem(&Config,(VOID *)(UINTN)Context,8);
 /* Exact native protocol0 config, already attached by our GLink transport. */
 if(Config!=(UINTN)mPad2DspIpcBase+0x7520)return EFI_COMPROMISED_DATA;
 mPad2DspSetup=L"Validate native IPC logical-to-physical route";
 S=Pad2DspIpcRoute(mPad2DspIpcBase,0x9000,mPad2DspIpcClients,&mPad2DspIpcExpected,
   &mPad2DspIpcActual,&mPad2DspIpcLocal,&mPad2DspIpcIndex);
 if(S!=EFI_SUCCESS)return S;
 UINT32 Signal[2]={3,2};
 /* Original GLink helper uses the cached handle and public IPCC slot5. Its
  * lazy initializer cannot run: the cache was just checked nonnull/equal. */
 mPad2DspSetup=L"Send native IPC notification";
 mPad2DspNativeStatus=(INT32)((UINT32(EFIAPI *)(UINT32 *))(UINTN)(mPad2DspGlinkBase+0x5128))(Signal);
 return mPad2DspNativeStatus==0?EFI_SUCCESS:EFI_DEVICE_ERROR;
}
STATIC VOID Pad2DspWait(VOID){gBS->Stall(1000);}
#include "Pad2DspStopPolicy.h"
STATIC VOID Pad2DspExplain(VOID){
 PAD2_DSP_STOP *D=&mPad2DspStop;CHAR16 Text[180];
 UnicodeSPrint(Text,sizeof(Text),L"DSP setup check: %s\r\n",mPad2DspSetup);Pad2Message(Text);
 UnicodeSPrint(Text,sizeof(Text),L"IPC logical client %u; physical index %u; route actual/expected %lx/%lx\r\n",mPad2DspIpcLocal,mPad2DspIpcIndex,mPad2DspIpcActual,mPad2DspIpcExpected);Pad2Message(Text);
 if(D->Existing){UnicodeSPrint(Text,sizeof(Text),L"Existing outgoing item at %lx (%u bytes); no takeover performed.\r\n",(UINT64)D->ExistingAt,(UINT32)D->ExistingBytes);Pad2Message(Text);}
 if(D->Nonzero)Pad2Message(L"New shared allocation contains nonzero data; no header overwritten.\r\n");
 UnicodeSPrint(Text,sizeof(Text),L"DSP stop: phase %u; status %r; polls %u/5000\r\n",(UINT32)D->Phase,D->Status,(UINT32)D->Polls);Pad2Message(Text);
 UnicodeSPrint(Text,sizeof(Text),L"SMEM out/in 429/443: %lx/%lx; bytes %u/%u\r\n",(UINT64)(UINTN)D->Tx,(UINT64)(UINTN)D->Rx,(UINT32)D->TxBytes,(UINT32)D->RxBytes);Pad2Message(Text);
 UnicodeSPrint(Text,sizeof(Text),L"Peer version %x flags %x; initial/latest %x/%x; entry %u\r\n",D->PeerVersion,D->PeerFlags,D->Initial,D->Latest,(UINT32)D->Index);Pad2Message(Text);
 UnicodeSPrint(Text,sizeof(Text),L"Request %u; fresh ACK %u; cleared %u; clear status %r\r\n",D->Requested,D->Acknowledged,D->Cleared,D->ClearStatus);Pad2Message(Text);
 UnicodeSPrint(Text,sizeof(Text),L"Memory type %u attrs %lx; native lookup %r; IPC result %d\r\n",(UINT32)mPad2DspRangeType,mPad2DspRangeAttrs,mPad2DspTransportStatus,mPad2DspNativeStatus);Pad2Message(Text);
}
STATIC EFI_STATUS Pad2DspServices(VOID){
 EFI_GUID Smem={0xf4e5c7d0,0xd239,0x47cb,{0xaa,0xcd,0x7f,0x66,0xef,0x76,0x32,0x38}};
 EFI_GUID Ipc={0x52858ad7,0x8b16,0x4137,{0x9c,0x64,0xdf,0xe0,0x4d,0x94,0x2e,0x80}};
 EFI_GUID Smp={0};CopyMem(&Smp,mPad2DspSmpGuidBytes,16);VOID *Existing=NULL;
 mPad2DspSetup=L"Reject existing SMP2P driver";
 if(gBS->LocateProtocol(&Smp,NULL,&Existing)!=EFI_NOT_FOUND||Existing)return EFI_ACCESS_DENIED;
 mPad2DspSetup=L"Locate native shared-memory and IPC services";
 if(gBS->LocateProtocol(&Smem,NULL,(VOID **)&mPad2DspSmem)!=EFI_SUCCESS||
    gBS->LocateProtocol(&Ipc,NULL,(VOID **)&mPad2DspIpc)!=EFI_SUCCESS||!mPad2DspSmem||!mPad2DspIpc)return EFI_UNSUPPORTED;
 mPad2DspSetup=L"Owned charging transport image identity";
 EFI_LOADED_IMAGE_PROTOCOL *L=NULL;
 if(!mPad2UsbChannelImage||gBS->HandleProtocol(mPad2UsbChannelImage,&gEfiLoadedImageProtocolGuid,(VOID **)&L)!=EFI_SUCCESS||
    !L||!L->ImageBase||L->ImageSize!=sizeof(Pad2ShutdownChannelImage))return EFI_COMPROMISED_DATA;
 mPad2DspGlinkBase=L->ImageBase;
 if(CompareMem(mPad2DspGlinkBase+0x5128,mPad2DspGlinkSignalCode,32)||
    *(UINT64 *)(VOID *)(mPad2DspGlinkBase+0xd3a8)!=(UINTN)gBS||
    *(UINT64 *)(VOID *)(mPad2DspGlinkBase+0xd5d0)!=(UINTN)mPad2DspSmem)return EFI_COMPROMISED_DATA;
 mPad2DspSetup=L"Pinned native shared-memory and IPC image identities";
 EFI_HANDLE *Handles=NULL;UINTN N=0;EFI_STATUS S=gBS->LocateHandleBuffer(ByProtocol,&gEfiLoadedImageProtocolGuid,NULL,&N,&Handles);
 if(S!=EFI_SUCCESS)return S;UINTN FoundSmem=0,FoundIpc=0;
 for(UINTN I=0;I<N;++I){L=NULL;
  if(gBS->HandleProtocol(Handles[I],&gEfiLoadedImageProtocolGuid,(VOID **)&L)!=EFI_SUCCESS||!L||!L->ImageBase)continue;
  UINT8 *B=L->ImageBase;
  if(L->ImageSize==0xa000&&mPad2DspSmem==(UINT64 *)(VOID *)(B+0x8098)&&mPad2DspSmem[0]==0x10001&&
    mPad2DspSmem[3]==(UINTN)B+0x14ac&&mPad2DspSmem[4]==(UINTN)B+0x14c0&&
    !CompareMem(B+0x14ac,mPad2DspSmemCode,32))FoundSmem++;
  if(L->ImageSize==0x9000&&mPad2DspIpc==(UINT64 *)(VOID *)(B+0x70a8)&&mPad2DspIpc[0]==0x10002&&
    mPad2DspIpc[5]==(UINTN)B+0x14f4&&!CompareMem(B+0x2574,mPad2DspIpcCode,32)){FoundIpc++;mPad2DspIpcBase=B;}
 }
 FreePool(Handles);return FoundSmem==1&&FoundIpc==1?EFI_SUCCESS:EFI_UNSUPPORTED;
}
STATIC EFI_STATUS Pad2DspStart(VOID){
 EFI_STATUS S=Pad2DspServices();
 if(S==EFI_SUCCESS)S=Pad2DspPrepare();else mPad2DspStop.Status=S;
 if(S==EFI_SUCCESS)Pad2Message(L"Orderly DSP stop channel ready; acknowledgement is clear.\r\n");
 return S;
}
#endif

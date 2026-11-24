#ifndef PAD2_USB_PIL_STOP_H
#define PAD2_USB_PIL_STOP_H
#include "Pad2ScmObserver.h"
/* Application-TPL cleanup only, before the first real ExitBootServices call.
 * Uses original proxy and SCM protocol methods for PAS shutdown of ADSP ID1
 * only. Caller must have started ADSP with this exact private config.
 * Pad2OsRange is the qualified heap-object validator, not a permissive cast.
 * Unlike native PIL, require both proxy results and the secure service result.
 * Hardware cleanup remains unqualified; do not install this candidate yet. */
#ifndef PAD2_USB_PROXY_STOP_BEGIN_RVA
#define PAD2_USB_PROXY_STOP_BEGIN_RVA 0xa430
#endif
#ifndef PAD2_USB_PROXY_BEGIN_STOP
#define PAD2_USB_PROXY_BEGIN_STOP(B) ((EFI_STATUS(EFIAPI *)(VOID))(UINTN)((B)+PAD2_USB_PROXY_STOP_BEGIN_RVA))()
#endif
#ifndef PAD2_USB_PROXY_STOP_CALL
#define PAD2_USB_PROXY_STOP_CALL(P,E) ((EFI_STATUS(EFIAPI *)(UINT32,VOID *))(UINTN)(P)[1])((E),NULL)
#endif
#ifndef PAD2_USB_SCM_STOP_CALL
#define PAD2_USB_SCM_STOP_CALL(P,A,R) ((EFI_STATUS(EFIAPI *)(VOID *,UINT32,UINT32,UINT64 *,UINT64 *))(UINTN)(P)[7])((P),0x02000206,1,(A),(R))
#endif
STATIC CONST CHAR16 *mPad2UsbPilCheck;
STATIC UINT64 mPad2UsbPilSecureResult[4];
STATIC UINTN mPad2UsbPilMismatch;
STATIC EFI_STATUS Pad2UsbPilStop(UINT64 *Pil,UINT8 *Base,UINTN ImageBytes,CONST UINT8 *Expected,
 UINT64 *Scm,UINT8 *ScmBase,UINTN ScmBytes,UINT64 *Proxy,UINT8 *ProxyBase,UINTN ProxyBytes) {
 Pad2Message(L"ADSP cleanup: validating owned firmware context...\r\n");
 mPad2UsbPilCheck=L"Native cleanup service identities";mPad2UsbPilMismatch=MAX_UINTN;
 for(UINTN I=0;I<4;++I)mPad2UsbPilSecureResult[I]=0;
 if(!Pil||!Base||!Expected||ImageBytes<0x1d2a8||Pil[0]!=0x10005||
    Pil[2]!=(UINTN)Base+0x1774||Pil[4]!=(UINTN)Base+0x17b4||Pil[5]!=(UINTN)Base+0x17d4)return EFI_UNSUPPORTED;
 if(!Scm||!ScmBase||ScmBytes<0xb5a8||Scm[0]!=0x50002||Scm[7]!=(UINTN)ScmBase+0x2410||
    !Proxy||!ProxyBase||ProxyBytes<PAD2_USB_PROXY_STOP_BEGIN_RVA+64||Proxy[0]!=0x10000||Proxy[1]!=(UINTN)ProxyBase+0x1858||
    !gBS||!gBS->RaiseTPL||!gBS->RestoreTPL)return EFI_UNSUPPORTED;
 mPad2UsbPilCheck=L"Native PIL context table bounds";
 UINT32 Count=0,ConfigCount=0;CopyMem(&Count,Base+0x18494,4);CopyMem(&ConfigCount,Base+0x1cfb8,4);
 if(!Count||Count>32||!ConfigCount||ConfigCount>32)return EFI_COMPROMISED_DATA;
 UINT8 *Config=NULL,*Private=NULL;UINTN Matches=0;
 /* Native lookup scans all32 slots and asserts on duplicate IDs. Validate the
  * same full table first, including unused count-tail slots. */
 for(UINTN I=0;I<32;++I){UINT64 Entry[2];CopyMem(Entry,Base+0x18498+I*16,16);
  if(I>=Count&&(Entry[0]||Entry[1]))return EFI_COMPROMISED_DATA;
  if(!Entry[0]){if(Entry[1])return EFI_COMPROMISED_DATA;continue;}
  mPad2UsbPilCheck=L"Native PIL context allocation";
  UINT8 *C=(VOID *)(UINTN)Entry[0];UINTN Start=(UINTN)Base+0x188b8,At=(UINTN)C;
  /* Native1880 copies the caller's config into its registered STATIC array,
   * not a heap record. Permit code-backed data only at this exact pinned
   * table/stride, bounded by the native registered-config count. */
  if(At<Start||At-Start>=ConfigCount*568u||(At-Start)%568u)return EFI_COMPROMISED_DATA;
  EFI_STATUS S=Pad2OsRange(C,568,8,TRUE);if(S!=EFI_SUCCESS)return S;
  UINT32 Id=0;CopyMem(&Id,C+236,4);
  if(Id==1){Matches++;Config=C;Private=(VOID *)(UINTN)Entry[1];}
 }
 mPad2UsbPilCheck=L"Unique owned ADSP context";
 if(Matches!=1||!Private)return EFI_COMPROMISED_DATA;
 mPad2UsbPilCheck=L"Owned ADSP private allocation";
 EFI_STATUS S=Pad2OsRange(Private,192,8,FALSE);if(S!=EFI_SUCCESS)return S;
 UINT32 Type=0,Running=0;CopyMem(&Type,Config+8,4);CopyMem(&Running,Private+44,4);
 mPad2UsbPilCheck=L"Owned ADSP configuration identity and running state";
 for(UINTN I=0;I<568;++I)if(Config[I]!=Expected[I]){mPad2UsbPilMismatch=I;break;}
 if((Type!=2&&Type!=3)||Config[257]||Running!=1||CompareMem(Config,Expected,568))return EFI_COMPROMISED_DATA;
 /* No recursive shutdown of another image through PreImage/PostImage. The
  * source adapter explicitly loaded the authenticated DTB before ADSP. */
 mPad2UsbPilCheck=L"No recursive firmware shutdown dependencies";
 for(UINTN I=372;I<500;++I)if(Config[I])return EFI_UNSUPPORTED;
 /* Stop timer-based proxy unvotes from interleaving this matched pair.
  * SCM's public implementation raises TPL_CALLBACK itself, so never call it
  * from TPL_NOTIFY or an ExitBootServices notification. */
 mPad2UsbPilCheck=L"Application priority for firmware cleanup";
 Pad2Message(L"ADSP cleanup: ownership checks passed; setting cleanup priority...\r\n");
 EFI_TPL Old=gBS->RaiseTPL(TPL_HIGH_LEVEL);
 if(Old!=TPL_APPLICATION){gBS->RestoreTPL(Old);return EFI_ACCESS_DENIED;}
 gBS->RestoreTPL(TPL_CALLBACK);
 mPad2UsbPilCheck=L"Cancel delayed ADSP power callbacks";
 Pad2Message(L"ADSP cleanup: cancelling owned delayed power callbacks...\r\n");
 S=PAD2_USB_PROXY_BEGIN_STOP(ProxyBase);
 Pad2Message(L"ADSP cleanup: callback cancellation returned.\r\n");
 if(S!=EFI_SUCCESS){gBS->RestoreTPL(Old);return S;}
 mPad2UsbPilCheck=L"Protect ADSP power resources for shutdown";
 Pad2Message(L"ADSP cleanup: entering native shutdown power vote...\r\n");
 S=PAD2_USB_PROXY_STOP_CALL(Proxy,8);
 Pad2Message(L"ADSP cleanup: native shutdown power vote returned.\r\n");
 if(S==EFI_SUCCESS) {
#ifdef PAD2_DSP_STOP_HANDSHAKE
  mPad2UsbPilCheck=L"Fresh orderly DSP stop acknowledgement";
  Pad2Message(L"Requesting orderly DSP stop; waiting up to five seconds...\r\n");
  S=Pad2DspRequestStop();Pad2DspExplain();
  if(S!=EFI_SUCCESS){gBS->RestoreTPL(Old);return S;}
  Pad2Message(L"DSP stop acknowledged; request cleared. Entering secure shutdown.\r\n");
#endif
  UINT64 Args[10]={1},Results[4]={0};
  mPad2UsbPilCheck=L"Stop ADSP secure service";
  Pad2Message(L"ADSP cleanup: entering native secure ADSP shutdown...\r\n");
#ifdef PAD2_USB_SCM_ARM_RVA
  S=Pad2ScmObserverBegin(ScmBase,ScmBytes);
  if(S!=EFI_SUCCESS){gBS->RestoreTPL(Old);return S;}
#endif
  S=PAD2_USB_SCM_STOP_CALL(Scm,Args,Results);
#ifdef PAD2_USB_SCM_ARM_RVA
  EFI_STATUS Observed=Pad2ScmObserverEnd(ScmBase);
#endif
  Pad2Message(L"ADSP cleanup: native secure ADSP shutdown returned.\r\n");
  CopyMem(mPad2UsbPilSecureResult,Results,sizeof(Results));
  if(S==EFI_SUCCESS&&(Results[0]!=1||Results[1]!=0))S=EFI_DEVICE_ERROR;
  if(S==EFI_SUCCESS){
   /* Hardware stopped. Preserve this truth even if later resource release
    * fails and caller must stop for physical reset. No other context edits. */
   Running=0;CopyMem(Private+44,&Running,4);
#ifdef PAD2_USB_SCM_ARM_RVA
   if(Observed!=EFI_SUCCESS){gBS->RestoreTPL(Old);return Observed;}
#endif
   mPad2UsbPilCheck=L"Release ADSP shutdown power resources";
   Pad2Message(L"ADSP cleanup: releasing native shutdown power vote...\r\n");
   S=PAD2_USB_PROXY_STOP_CALL(Proxy,16);
   Pad2Message(L"ADSP cleanup: native shutdown power release returned.\r\n");
  }
 }
 Pad2Message(L"ADSP cleanup: restoring application priority...\r\n");
 gBS->RestoreTPL(Old);
 Pad2Message(L"ADSP cleanup: application priority restored.\r\n");
 return S;
}
#endif

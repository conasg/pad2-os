#ifndef PAD2_USB_SHUTDOWN_H
#define PAD2_USB_SHUTDOWN_H
/* Explicit terminal action, separate from OS handoff. The charging channel and
 * owned ADSP stay live until the checked notification and final system-off.
 * Enabled only for the exact diagnostic PMIC image bound by the builder. */
#ifdef PAD2_SHUTDOWN_STATE_AUDIT
#ifndef PAD2_ANDROID_ROLE_SHUTDOWN
#error State capture requires the qualified fresh Android-role comparison
#endif
#ifndef PAD2_STATE_AUDIT_CALLBACKS_EXTERNAL
#include "Pad2ShutdownStateAudit.h"
#endif
#endif
STATIC BOOLEAN mPad2ShutdownAttempted,mPad2ShutdownIdentity;
STATIC CONST CHAR16 *mPad2ShutdownCheck;
STATIC EFI_STATUS mPad2ShutdownStatus;
#ifdef PAD2_ANDROID_ROLE_SHUTDOWN
/* Experimental fresh-session comparison, not an Android shutdown emulation.
 * Retained stock battery_chg_shutdown explicitly writes DRP=0. Never infer
 * disabled-role=3 from the misleading source function name typec_disable. */
STATIC UINT32 mPad2ShutdownRoleBefore,mPad2ShutdownRoleAfter;
STATIC UINTN mPad2ShutdownRolePhase;
#endif
#ifndef PAD2_SHUTDOWN_SNAPSHOT
#define PAD2_SHUTDOWN_SNAPSHOT(B,D) ((EFI_STATUS(EFIAPI *)(UINT64 *))(UINTN)((B)+PAD2_USB_PMIC_SHUTDOWN_DIAGNOSTICS_RVA))((D))
#endif
#ifndef PAD2_SHUTDOWN_SEND
#define PAD2_SHUTDOWN_SEND(P) ((EFI_STATUS(EFIAPI *)(VOID))(UINTN)(P)[19])()
#endif
#if defined(PAD2_USB_PMIC_SHUTDOWN_SUBMIT_DIAGNOSTICS_RVA) && !defined(PAD2_SHUTDOWN_SUBMIT_SNAPSHOT)
#define PAD2_SHUTDOWN_SUBMIT_SNAPSHOT(B,D) ((EFI_STATUS(EFIAPI *)(UINT64 *))(UINTN)((B)+PAD2_USB_PMIC_SHUTDOWN_SUBMIT_DIAGNOSTICS_RVA))((D))
#endif
STATIC EFI_STATUS Pad2UsbShutdownIdentity(VOID) {
 mPad2ShutdownCheck=L"Check shutdown notification identity";
 if(!mPad2UsbPower.PmicBase||mPad2UsbPower.Pmic!=(UINT64 *)(mPad2UsbPower.PmicBase+0xb0b8)||
    mPad2UsbPower.Pmic[0]!=0x10009||mPad2UsbPower.Pmic[19]!=(UINTN)mPad2UsbPower.PmicBase+0x1ce0)
  return EFI_COMPROMISED_DATA;
 UINT32 Branch=0;CopyMem(&Branch,mPad2UsbPower.PmicBase+0x26b0,4);
 if(Branch!=PAD2_USB_PMIC_RX_BRANCH)return EFI_COMPROMISED_DATA;
 if(CompareMem(mPad2UsbPower.PmicBase+0xd008,mPad2ShutdownNotifyCode,sizeof(mPad2ShutdownNotifyCode))||
    CompareMem(mPad2UsbPower.PmicBase+PAD2_USB_PMIC_SHUTDOWN_DIAGNOSTICS_RVA,mPad2ShutdownDiagnosticsCode,sizeof(mPad2ShutdownDiagnosticsCode)))
  return EFI_COMPROMISED_DATA;
#ifdef PAD2_USB_PMIC_SHUTDOWN_SUBMIT_DIAGNOSTICS_RVA
 if(CompareMem(mPad2UsbPower.PmicBase+PAD2_USB_PMIC_SHUTDOWN_SUBMIT_DIAGNOSTICS_RVA,mPad2ShutdownSubmitCode,sizeof(mPad2ShutdownSubmitCode)))
  return EFI_COMPROMISED_DATA;
#endif
 mPad2ShutdownIdentity=TRUE;
 return EFI_SUCCESS;
}

STATIC EFI_STATUS Pad2UsbShutdownPrepare(VOID) {
 EFI_STATUS S;UINT32 Value=0;
 if(mPad2ShutdownAttempted)return EFI_ACCESS_DENIED;
 mPad2ShutdownAttempted=TRUE;
 mPad2ShutdownCheck=L"Check shutdown execution state";
 if(mPad2UsbCleaning||!gBS->RaiseTPL||!gBS->RestoreTPL)return EFI_ACCESS_DENIED;
 EFI_TPL Old=gBS->RaiseTPL(TPL_HIGH_LEVEL);gBS->RestoreTPL(Old);
 if(Old!=TPL_APPLICATION)return EFI_ACCESS_DENIED;
#define PAD2_SHUTDOWN_STEP(Label,Call) do {mPad2ShutdownCheck=(Label);S=(Call);if(S!=EFI_SUCCESS)return S;} while(0)
 if(!mPad2UsbPower.Started){
  /* A completed or partially attempted host session cannot be restarted. */
  if(mPad2UsbHostActive||mPad2UsbHostAttempted||mPad2UsbExitArmed||
     mPad2UsbPower.Watch||mPad2UsbPower.Powered||mPad2UsbPower.RoleChanged||mPad2UsbPower.PriorRole||mPad2UsbChannelImage)
   return EFI_ACCESS_DENIED;
#ifdef PAD2_SHUTDOWN_STATE_AUDIT
  PAD2_SHUTDOWN_STEP(L"Capture state before firmware",Pad2StateCapture(0));
#endif
  PAD2_SHUTDOWN_STEP(L"Qualify shutdown firmware services",Pad2UsbPowerFind());
  S=Pad2UsbShutdownIdentity();if(S!=EFI_SUCCESS)return S;
  PAD2_SHUTDOWN_STEP(L"Own a fresh shutdown firmware session",Pad2UsbPowerProxyArm());
  mPad2ShutdownCheck=L"Start the checked charging firmware";
  Pad2UsbPowerFirmwareStart(); /* Native startup failure is already terminal. */
  mPad2UsbPower.Started=TRUE;
 }else{
#ifdef PAD2_ANDROID_ROLE_SHUTDOWN
  /* This comparison deliberately excludes the unresolved host/DSP teardown. */
  mPad2ShutdownCheck=L"Android-role comparison requires a fresh session";
  return EFI_ACCESS_DENIED;
#endif
  if(!mPad2UsbHostActive||!mPad2UsbHostAttempted||!mPad2UsbExitArmed||
     gBS->ExitBootServices!=Pad2UsbExit||!mPad2UsbOriginalExit||
     mPad2UsbPower.PriorRole>3||!mPad2UsbPower.Watch||
     !mPad2UsbPower.RoleChanged)return EFI_ACCESS_DENIED; /* R28: start always re-detects */
  S=Pad2UsbShutdownIdentity();if(S!=EFI_SUCCESS)return S;
  if(mPad2UsbPower.Watch){
   PAD2_SHUTDOWN_STEP(L"Stop USB source-role monitor",gBS->SetTimer(mPad2UsbPower.Watch,TimerCancel,0));
   PAD2_SHUTDOWN_STEP(L"Close USB source-role monitor",gBS->CloseEvent(mPad2UsbPower.Watch));
   mPad2UsbPower.Watch=NULL;
  }
  PAD2_SHUTDOWN_STEP(L"Check USB monitor remained healthy",mPad2UsbPower.WatchError);
  PAD2_SHUTDOWN_STEP(L"Quiesce USB host before shutdown",Pad2UsbHostQuiesce());
  PAD2_SHUTDOWN_STEP(L"Disable USB drive power",Pad2UsbPowerRequest(Pad2UpBoost,TRUE,0,&Value));
  mPad2UsbPower.Powered=FALSE;
  if(mPad2UsbPower.RoleChanged){
   PAD2_SHUTDOWN_STEP(L"Return Type-C to dual-role before shutdown",Pad2UsbPowerRequest(Pad2UpTypeC,TRUE,0,&Value)); /* R28: stock shutdown value */
   mPad2UsbPower.RoleChanged=FALSE;
  }
  mPad2ShutdownCheck=L"Restore the boot-service exit entry";
  Pad2UsbDisarm(); /* Restores table/CRC only, not the OS cleanup callback. */
 }
 PAD2_SHUTDOWN_STEP(L"Verify owned charging firmware",Pad2UsbPowerProxyStatus());
#ifdef PAD2_ANDROID_ROLE_SHUTDOWN
#ifdef PAD2_SHUTDOWN_STATE_AUDIT
 PAD2_SHUTDOWN_STEP(L"Capture state after firmware",Pad2StateCapture(1));
#endif
 mPad2ShutdownRolePhase=1;
 PAD2_SHUTDOWN_STEP(L"Read Type-C role before shutdown",Pad2UsbPowerRequest(Pad2UpTypeC,FALSE,0,&mPad2ShutdownRoleBefore));
 if(mPad2ShutdownRoleBefore>3)return EFI_COMPROMISED_DATA;
 mPad2ShutdownRolePhase=2;
 /* Always submit, including when the initial read is already DRP. Each call
  * uses the pinned transaction adapter: matching reply, TX/RX completion,
  * bounded polling and a poisoned session after ambiguous failure. */
 PAD2_SHUTDOWN_STEP(L"Set stock shutdown Type-C dual-role mode",Pad2UsbPowerRequest(Pad2UpTypeC,TRUE,0,&Value));
 mPad2ShutdownRolePhase=3;
 PAD2_SHUTDOWN_STEP(L"Read back shutdown Type-C dual-role mode",Pad2UsbPowerRequest(Pad2UpTypeC,FALSE,0,&mPad2ShutdownRoleAfter));
 if(mPad2ShutdownRoleAfter!=0)return EFI_COMPROMISED_DATA;
 mPad2ShutdownRolePhase=4;
 PAD2_SHUTDOWN_STEP(L"Verify charging firmware after role request",Pad2UsbPowerProxyStatus());
 mPad2ShutdownRolePhase=5;
#ifdef PAD2_SHUTDOWN_STATE_AUDIT
 PAD2_SHUTDOWN_STEP(L"Capture state after Type-C role",Pad2StateCapture(2));
 mPad2ShutdownCheck=L"Capture comparison: deliver shutdown notification";
 Old=gBS->RaiseTPL(TPL_NOTIFY);
 if(Old!=TPL_APPLICATION){gBS->RestoreTPL(Old);return EFI_ACCESS_DENIED;}
 S=PAD2_SHUTDOWN_SEND(mPad2UsbPower.Pmic);gBS->RestoreTPL(Old);
 if(S!=EFI_SUCCESS)return S;
 PAD2_SHUTDOWN_STEP(L"Capture state after shutdown acknowledgement",Pad2StateCapture(3));
 Pad2StateReport(); /* Terminal display; this mode NEVER requests system-off. */
 return EFI_ABORTED; /* Fail closed even if the reporter unexpectedly returns. */
#endif
 /* The retained vendor reboot notifier contains only optional shipping mode.
  * Omit the generic 0x47 notice in this isolated comparison. No shipping,
  * gauge, raw wake-trigger or interrupt-clear writes are added. */
#undef PAD2_SHUTDOWN_STEP
 return EFI_SUCCESS;
#else
 Pad2Message(L"Waiting for charging firmware to acknowledge shutdown...\r\n");
 mPad2ShutdownCheck=L"Deliver shutdown notification and return its receive buffer";
 /* As for USB property requests, poll explicitly at NOTIFY so timer clients
  * cannot interleave another channel transaction. Restore priority on error. */
 Old=gBS->RaiseTPL(TPL_NOTIFY);
 if(Old!=TPL_APPLICATION){gBS->RestoreTPL(Old);return EFI_ACCESS_DENIED;}
 S=PAD2_SHUTDOWN_SEND(mPad2UsbPower.Pmic);
 gBS->RestoreTPL(Old);
#undef PAD2_SHUTDOWN_STEP
 return S;
#endif
}

STATIC VOID Pad2UsbShutdownFailure(EFI_STATUS Status) {
 mPad2ShutdownStatus=Status;
#ifdef PAD2_SHUTDOWN_STATE_AUDIT
 if(Pad2StateCaptureFailed()){Pad2DiagnosticScreen();Pad2StateSummary();Pad2StateExplainCaptureFailure();AuditStop((CHAR16 *)mPad2ShutdownCheck,Status);}
#endif
 Pad2DiagnosticScreen();CHAR16 Text[192];
 UnicodeSPrint(Text,sizeof(Text),L"Shut down stopped: %s\r\nStatus: %r\r\n",mPad2ShutdownCheck?mPad2ShutdownCheck:L"Unknown step",Status);Pad2Message(Text);
#ifdef PAD2_ANDROID_ROLE_SHUTDOWN
 UnicodeSPrint(Text,sizeof(Text),L"Type-C comparison phase %lu; before %u; readback %u\r\n",mPad2ShutdownRolePhase,mPad2ShutdownRoleBefore,mPad2ShutdownRoleAfter);Pad2Message(Text);
 Pad2UsbPowerExplain();
#endif
 if(mPad2ShutdownIdentity){UINT64 D[20]={0};
  EFI_STATUS S=PAD2_SHUTDOWN_SNAPSHOT(mPad2UsbPower.PmicBase,D);
  if(S==EFI_SUCCESS&&D[0]==0x5041443253443031ULL&&D[1]==0){
   Pad2Message(L"Shutdown delivery was not started.\r\n");
  }else if(S==EFI_SUCCESS&&D[0]==0x5041443253443031ULL){
   UnicodeSPrint(Text,sizeof(Text),L"Send: %r; native %d. Poll: %r; native %d\r\n",(EFI_STATUS)D[2],(INT32)D[3],(EFI_STATUS)D[4],(INT32)D[5]);Pad2Message(Text);
   UnicodeSPrint(Text,sizeof(Text),L"Polls: %lu. Replies: %lu. Last reply: %lu bytes\r\n",D[6],D[7],D[8]);Pad2Message(Text);
   UnicodeSPrint(Text,sizeof(Text),L"Reply owner %x; type %u; opcode %x; handling %u\r\n",(UINT32)D[9],(UINT32)D[10],(UINT32)D[11],(UINT32)D[12]);Pad2Message(Text);
   UnicodeSPrint(Text,sizeof(Text),L"Buffer return: %r. Receive error: %r\r\n",(EFI_STATUS)D[13],(EFI_STATUS)D[16]);Pad2Message(Text);
   UnicodeSPrint(Text,sizeof(Text),L"Acknowledged %u; rejected %u; transmit complete %u\r\n",(UINT32)D[14],(UINT32)D[15],(UINT32)D[18]);Pad2Message(Text);
   UnicodeSPrint(Text,sizeof(Text),L"Delivery: %r; phase %u; ready flags %x\r\n",(EFI_STATUS)D[17],(UINT32)D[1],(UINT32)D[19]);Pad2Message(Text);
  }else Pad2Message(L"Shutdown delivery report unavailable.\r\n");
#ifdef PAD2_USB_PMIC_SHUTDOWN_SUBMIT_DIAGNOSTICS_RVA
  UINT64 T[8]={0};S=PAD2_SHUTDOWN_SUBMIT_SNAPSHOT(mPad2UsbPower.PmicBase,T);
  if(S==EFI_SUCCESS&&T[0]==0x5041443253533031ULL){
   UnicodeSPrint(Text,sizeof(Text),L"Submission attempts %lu; no buffer %lu; wait polls %lu; accepted %u\r\n",T[1],T[2],T[3],(UINT32)T[4]);Pad2Message(Text);
   UnicodeSPrint(Text,sizeof(Text),L"Submission: %r; first/last native %d/%d\r\n",(EFI_STATUS)T[5],(INT32)T[6],(INT32)T[7]);Pad2Message(Text);
  }else Pad2Message(L"Shutdown submission report unavailable.\r\n");
#endif
 }else Pad2Message(L"Shutdown notification was not attempted.\r\n");
 Pad2Stop(L"Shutdown requires physical reset",EFI_ERROR(Status)?Status:EFI_DEVICE_ERROR);
}
#endif

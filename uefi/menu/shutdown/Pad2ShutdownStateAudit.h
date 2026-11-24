#ifndef PAD2_SHUTDOWN_STATE_AUDIT_H
#define PAD2_SHUTDOWN_STATE_AUDIT_H
/* Terminal observation adapter. Reuse the full hardware-passed read-only engine
 * with strict current-memory, relocated-code and stable mapping checks. The
 * surrounding controlled startup/role/notification operations are NOT read-only.
 * This observer never clears interrupts, changes registers or requests off. */
#ifndef PAD2_STATE_AUDIT_ENGINE_PRESENT
#define PAD2_AUDIT_STOP_FOOTER L"No system-off requested. Physical reset required.\r\n"
#define Pad2BootMenu Pad2UnusedStandaloneReadOnlyAudit
#include "Pad2PmicExitAudit.c"
#undef Pad2BootMenu
#endif
#define PAD2_STATE_AUDIT_PHASES 4
#define PAD2_STATE_AUDIT_TARGETS 72
typedef struct {
 PAD2_IRQ_TARGET Target;int Permission;
 UINT8 Enabled,Latched;
 EFI_STATUS EnableStatus,LatchStatus;
 UINT32 EnableNative,EnableBytes,LatchNative,LatchBytes;
} PAD2_STATE_IRQ;
typedef struct {
 PAD2_STATE_IRQ Irqs[PAD2_STATE_AUDIT_TARGETS];
 EFI_STATUS Status,PonStatus,AuxStatus[4];
 UINT8 Pon[2][117],PonMeta[3],Aux[4];
 UINTN Step,TargetIndex;BOOLEAN Complete,TablesChanged;
} PAD2_STATE_PHASE;
STATIC PAD2_STATE_PHASE mPad2StatePhases[PAD2_STATE_AUDIT_PHASES];
STATIC UINTN mPad2StateCount;STATIC UINT32 mPad2StateAttempts;
STATIC CONST CHAR16 *mPad2StateNames[]={L"Before firmware",L"After firmware",L"After Type-C role",L"After shutdown ACK"};
STATIC EFI_STATUS Pad2StateAcquire(VOID){
 if(mAudit.Base)return EFI_ALREADY_STARTED;
 VOID *Protocol=NULL;EFI_STATUS S=gBS->LocateProtocol(&mAuditSpmiGuid,NULL,&Protocol);
 if(S!=EFI_SUCCESS||!Protocol)return S==EFI_SUCCESS?EFI_NOT_FOUND:S;
 mAudit.Protocol=Protocol;EFI_HANDLE *Handles=NULL;UINTN Count=0;
 S=gBS->LocateHandleBuffer(ByProtocol,&gEfiLoadedImageProtocolGuid,NULL,&Count,&Handles);
 if(S!=EFI_SUCCESS)return S;
 for(UINTN I=0;I<Count;++I){EFI_LOADED_IMAGE_PROTOCOL *L=NULL;
  if(gBS->HandleProtocol(Handles[I],&gEfiLoadedImageProtocolGuid,(VOID **)&L)!=EFI_SUCCESS||!L)continue;
  if(Pad2OsRange(L,sizeof(*L),8,FALSE)!=EFI_SUCCESS)continue;
  if((UINTN)L->ImageBase>MAX_UINT64-L->ImageSize||L->ImageSize<0xa000||L->ImageSize>0x100000)continue;
  if((UINTN)Protocol==(UINTN)L->ImageBase+0x7098){mAudit.ImageHandle=Handles[I];mAudit.Base=L->ImageBase;mAudit.Size=(UINTN)L->ImageSize;break;}
 }
 FreePool(Handles);if(!mAudit.Base)return EFI_NOT_FOUND;
 return AuditEnvironment(&mAudit);
}
STATIC BOOLEAN Pad2StateReadFatal(EFI_STATUS S){
 return S!=EFI_SUCCESS&&S!=EFI_DEVICE_ERROR&&S!=EFI_ACCESS_DENIED;
}
STATIC EFI_STATUS Pad2StateCapture(UINTN Phase){
 if(Phase>=PAD2_STATE_AUDIT_PHASES||Phase!=mPad2StateCount||(mPad2StateAttempts&(1u<<Phase)))return EFI_ACCESS_DENIED;
 mPad2StateAttempts|=1u<<Phase;
 PAD2_STATE_PHASE *P=&mPad2StatePhases[Phase];
 P->Step=1;
 if(Phase==0){P->Status=Pad2StateAcquire();if(P->Status!=EFI_SUCCESS)return P->Status;}
 PAD2_SPMI_SOURCE Source={&mAudit,(UINTN)mAudit.Base,mAudit.Size,AuditEnvironment,AuditCopy};
 /* Requalify a baseline at each named boundary; do not silently replace it
  * within acquisition. A changed route mid-read still aborts the phase. */
 P->Step=2;P->Status=Pad2SpmiSnapshot(&Source,&mAudit.Current,&mAudit.Scratch,&mAudit.Diag);
 if(P->Status!=EFI_SUCCESS)return P->Status;
 P->TablesChanged=Phase>0&&!Pad2BindingSame(&mAudit.Tables,&mAudit.Current);
 CopyMem(&mAudit.Tables,&mAudit.Current,sizeof(mAudit.Tables));
 for(UINTN I=0;I<PAD2_STATE_AUDIT_TARGETS;++I){PAD2_STATE_IRQ *R=&P->Irqs[I];R->Target=Pad2NativeIrqTargets[I];
  R->EnableStatus=R->LatchStatus=EFI_NOT_READY;R->EnableNative=R->LatchNative=MAX_UINT32;
  R->Permission=AuditPermission(R->Target.Bus,R->Target.Slave,(UINT8)(R->Target.Peripheral>>8),1);
  if(R->Permission!=Pad2MapOk)continue;
  P->Step=3;P->TargetIndex=I;R->EnableStatus=AuditRead(R->Target.Bus,R->Target.Slave,(UINT16)(R->Target.Peripheral+0x15),&R->Enabled);
  R->EnableNative=mAudit.LastNative;R->EnableBytes=mAudit.LastBytes;
  if(Pad2StateReadFatal(R->EnableStatus))return P->Status=R->EnableStatus;
  if(R->EnableStatus!=EFI_SUCCESS)continue;
  P->Step=4;R->LatchStatus=AuditRead(R->Target.Bus,R->Target.Slave,(UINT16)(R->Target.Peripheral+0x18),&R->Latched);
  R->LatchNative=mAudit.LastNative;R->LatchBytes=mAudit.LastBytes;
  if(Pad2StateReadFatal(R->LatchStatus))return P->Status=R->LatchStatus;
 }
 /* Exact retained Pad2 addresses only. Control bytes are observed only after
  * reading a route-validated Gen3 subtype; no old-generation offsets are substituted. */
 P->Step=5;P->AuxStatus[0]=AuditRead(0,0,0x7f5e,&P->Aux[0]);
 if(Pad2StateReadFatal(P->AuxStatus[0]))return P->Status=P->AuxStatus[0];
 P->Step=6;P->AuxStatus[1]=AuditRead(0,0,0x0805,&P->Aux[1]);
 if(Pad2StateReadFatal(P->AuxStatus[1]))return P->Status=P->AuxStatus[1];
 P->AuxStatus[2]=P->AuxStatus[3]=EFI_UNSUPPORTED;
 if(P->AuxStatus[1]==EFI_SUCCESS&&(P->Aux[1]==8||P->Aux[1]==9)){
  P->Step=7;P->AuxStatus[2]=AuditRead(0,0,0x0852,&P->Aux[2]);
  if(Pad2StateReadFatal(P->AuxStatus[2]))return P->Status=P->AuxStatus[2];
  P->Step=8;P->AuxStatus[3]=AuditRead(0,0,0x0853,&P->Aux[3]);
 }
 for(UINTN I=0;I<4;++I)if(Pad2StateReadFatal(P->AuxStatus[I])&&P->AuxStatus[I]!=EFI_UNSUPPORTED)return P->Status=P->AuxStatus[I];
 P->Step=9;P->PonStatus=AuditPonRead();
 if(Pad2StateReadFatal(P->PonStatus))return P->Status=P->PonStatus;
 if(P->PonStatus==EFI_SUCCESS){CopyMem(P->Pon,mPon,sizeof(P->Pon));CopyMem(P->PonMeta,mPonMeta,sizeof(P->PonMeta));}
 P->Step=10;P->Complete=TRUE;P->Status=EFI_SUCCESS;++mPad2StateCount;return EFI_SUCCESS;
}
STATIC BOOLEAN Pad2StateSameIrq(CONST PAD2_STATE_IRQ *A,CONST PAD2_STATE_IRQ *B){
 return A->Permission==B->Permission&&A->EnableStatus==B->EnableStatus&&A->LatchStatus==B->LatchStatus&&
 A->EnableNative==B->EnableNative&&A->EnableBytes==B->EnableBytes&&A->LatchNative==B->LatchNative&&A->LatchBytes==B->LatchBytes&&
 (A->EnableStatus!=EFI_SUCCESS||A->Enabled==B->Enabled)&&(A->LatchStatus!=EFI_SUCCESS||A->Latched==B->Latched);
}
STATIC BOOLEAN Pad2StateCaptureFailed(VOID){
 return mPad2StateCount<PAD2_STATE_AUDIT_PHASES&&(mPad2StateAttempts&(1u<<mPad2StateCount))&&!mPad2StatePhases[mPad2StateCount].Complete;
}
STATIC VOID Pad2StateExplainCaptureFailure(VOID){
 if(!Pad2StateCaptureFailed())return;
 PAD2_STATE_PHASE *P=&mPad2StatePhases[mPad2StateCount];
 AuditLine(L"Capture phase %lu; step %lu; target index %lu\r\n",mPad2StateCount,P->Step,P->TargetIndex,0);
 AuditLine(L"Last native read: result 0x%lx; bytes %lu\r\n",mAudit.LastNative,mAudit.LastBytes,0,0);
 if(P->Step==9)AuditLine(L"PON metadata: raw count %lu; offset 0x%lx; bank %lu\r\n",mPonMeta[0],mPonMeta[1],mPonMeta[2],0);
}
STATIC VOID Pad2StateSummary(VOID){
 AuditClear();AuditText(L"PMIC STATE COMPARISON - NO SYSTEM-OFF REQUEST\r\n");CHAR16 T[200];
 for(UINTN P=0;P<mPad2StateCount;++P){UINTN Active=0,Denied=0,Failed=0,Changed=0;
  for(UINTN I=0;I<PAD2_STATE_AUDIT_TARGETS;++I){PAD2_STATE_IRQ *R=&mPad2StatePhases[P].Irqs[I];
   if(R->Permission)++Denied;else if(R->EnableStatus||R->LatchStatus)++Failed;else if(R->Enabled||R->Latched)++Active;
   if(P&&!Pad2StateSameIrq(&mPad2StatePhases[P-1].Irqs[I],R))++Changed;
  }
  UnicodeSPrint(T,sizeof(T),L"%s: active %lu; refused %lu; errors %lu\r\n",mPad2StateNames[P],Active,Denied,Failed);AuditText(T);
  AuditLine(L"Changed since prior: %lu; mapping changed: %lu\r\n",Changed,mPad2StatePhases[P].TablesChanged,0,0);
 }
 AuditText(L"No interrupt cleared. Reset physically after recording pages.\r\n");
}
STATIC VOID Pad2StateAuxPage(UINTN Phase){
 PAD2_STATE_PHASE *P=&mPad2StatePhases[Phase];CHAR16 T[200];AuditClear();
 UnicodeSPrint(T,sizeof(T),L"%s - VALIDATED READ ROUTES\r\n",mPad2StateNames[Phase]);AuditText(T);
 CONST CHAR16 *Names[]={L"OS byte 0:0:7F5E",L"PON subtype 0:0:0805",L"Gen3 reset type 0:0:0852",L"Gen3 reset enable 0:0:0853"};
 for(UINTN I=0;I<4;++I){UnicodeSPrint(T,sizeof(T),L"%s: %r",Names[I],P->AuxStatus[I]);AuditText(T);
  if(P->AuxStatus[I]==EFI_SUCCESS)AuditLine(L"; byte 0x%02lx",P->Aux[I],0,0,0);AuditText(L"\r\n");}
 AuditText(L"Unavailable readings are unknown, not zero.\r\n");
}
STATIC VOID Pad2StateIrqPage(UINTN Phase,UINTN First){
 PAD2_STATE_PHASE *P=&mPad2StatePhases[Phase];CHAR16 T[200];AuditClear();
 UnicodeSPrint(T,sizeof(T),L"%s - IRQ DETAILS %lu..%lu\r\n",mPad2StateNames[Phase],First,First+5);AuditText(T);
 UINTN Entry=0;
 for(UINTN I=0;I<PAD2_STATE_AUDIT_TARGETS;++I){PAD2_STATE_IRQ *R=&P->Irqs[I];
  BOOLEAN Show=Phase?!Pad2StateSameIrq(&mPad2StatePhases[Phase-1].Irqs[I],R):R->Permission||R->EnableStatus||R->LatchStatus||R->Enabled||R->Latched;
  if(!Show)continue;if(Entry++<First||Entry>First+6)continue;
  AuditLine(L"Target %lu: bus %lu slave %lu base 0x%04lx\r\n",I,R->Target.Bus,R->Target.Slave,R->Target.Peripheral);
  UnicodeSPrint(T,sizeof(T),L"Ownership %d; enable %r; latch %r\r\n",R->Permission,R->EnableStatus,R->LatchStatus);AuditText(T);
  AuditLine(L"Native results %lx/%lx; bytes %lu/%lu\r\n",R->EnableNative,R->LatchNative,R->EnableBytes,R->LatchBytes);
  if(!R->EnableStatus&&!R->LatchStatus)AuditLine(L"Enable 0x%02lx; latch 0x%02lx\r\n",R->Enabled,R->Latched,0,0);
 }
}
STATIC BOOLEAN Pad2StateSamePon(CONST PAD2_STATE_PHASE *A,CONST PAD2_STATE_PHASE *B){
 return !A->PonStatus&&!B->PonStatus&&!CompareMem(A->PonMeta,B->PonMeta,sizeof(A->PonMeta))&&!CompareMem(A->Pon,B->Pon,sizeof(A->Pon));
}
STATIC VOID Pad2StatePonPage(UINTN Phase,UINTN First){
 PAD2_STATE_PHASE *P=&mPad2StatePhases[Phase];CHAR16 T[200];AuditClear();AuditText(L"FULL RETAINED POWER-EVENT HISTORY\r\n");
 UnicodeSPrint(T,sizeof(T),L"%s; entries from %lu\r\n",mPad2StateNames[Phase],First);AuditText(T);
 if(P->PonStatus){AuditLine(L"PON unavailable: 0x%lx\r\n",P->PonStatus,0,0,0);return;}
 UINTN Total=((UINTN)P->PonMeta[0]+1)*117,Entries=Total/4,End=(UINTN)P->PonMeta[2]*117+P->PonMeta[1]-0x4b;
 for(UINTN I=First;I<Entries&&I<First+18;++I){UINT8 E[4];UINTN Start=(End+Total-Entries*4+I*4)%Total;
  for(UINTN J=0;J<4;++J){UINTN At=(Start+J)%Total;E[J]=P->Pon[At/117][At%117];}
  AuditLine(L"%02lx / %02lx / %04lx\r\n",E[0],E[1],((UINTN)E[2]<<8)|E[3],0);
 }
 AuditText(L"History may precede this boot; capture itself did not power off.\r\n");
}
STATIC VOID Pad2StateReport(VOID){
 if(mPad2StateCount!=PAD2_STATE_AUDIT_PHASES)AuditStop(L"Incomplete state capture",EFI_NOT_READY);
 /* No repeated acquisition: render saved records only. Native platform
  * services and their existing background events remain live. */
 for(;;){Pad2StateSummary();gBS->Stall(20000000);
  for(UINTN P=0;P<mPad2StateCount;++P){Pad2StateAuxPage(P);gBS->Stall(20000000);
   UINTN Entries=0;for(UINTN I=0;I<PAD2_STATE_AUDIT_TARGETS;++I){PAD2_STATE_IRQ *R=&mPad2StatePhases[P].Irqs[I];
    if(P?!Pad2StateSameIrq(&mPad2StatePhases[P-1].Irqs[I],R):R->Permission||R->EnableStatus||R->LatchStatus||R->Enabled||R->Latched)++Entries;}
   for(UINTN I=0;I<Entries;I+=6){Pad2StateIrqPage(P,I);gBS->Stall(20000000);}
  }
  /* Always show the pre-start history. Display later history only when a
   * complete valid snapshot actually differs; unavailable is never equal. */
  for(UINTN P=0;P<mPad2StateCount;++P){
   if(P&&Pad2StateSamePon(&mPad2StatePhases[P-1],&mPad2StatePhases[P]))continue;
   PAD2_STATE_PHASE *History=&mPad2StatePhases[P];
   UINTN Entries=History->PonStatus?1:(((UINTN)History->PonMeta[0]+1)*117)/4;
   for(UINTN I=0;I<Entries;I+=18){Pad2StatePonPage(P,I);gBS->Stall(20000000);}
  }
 }
}
#endif

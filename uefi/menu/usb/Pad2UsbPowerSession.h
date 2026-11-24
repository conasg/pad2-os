#ifndef PAD2_USB_POWER_SESSION_H
#define PAD2_USB_POWER_SESSION_H
/* Shared production lifecycle. Native identity/authentication and transport
 * adapters remain separate so host fault tests run this exact ordering. */
STATIC struct {
 UINT64 *Pmic,*Pil,*Proxy,*Scm;
 UINT8 *PmicBase,*PilBase,*ProxyBase,*ScmBase;
 UINTN PilBytes,ProxyBytes,ScmBytes;
 EFI_EVENT Watch;
 EFI_STATUS WatchError;
 UINT32 PriorRole;
 BOOLEAN Started,Powered,RoleChanged;
 CONST CHAR16 *Check;
} mPad2UsbPower;
STATIC EFI_STATUS Pad2UsbPowerFind(VOID);
STATIC VOID Pad2UsbPowerRequire(CONST CHAR16 *,EFI_STATUS);
STATIC EFI_STATUS Pad2UsbPowerRequest(PAD2_UP_PROPERTY,BOOLEAN,UINT32,UINT32 *);
STATIC EFI_STATUS Pad2UsbPowerSource(UINT32 *,UINT32 *);
STATIC EFI_STATUS Pad2UsbPowerProxyArm(VOID);
STATIC EFI_STATUS Pad2UsbPowerProxyStatus(VOID);
STATIC VOID Pad2UsbPowerFirmwareStart(VOID);
STATIC EFI_STATUS Pad2UsbPowerChannelClose(VOID);
STATIC EFI_STATUS Pad2UsbPowerFirmwareStop(VOID);
STATIC EFI_STATUS Pad2UsbPowerOsRestore(UINTN *);
STATIC EFI_STATUS Pad2UsbHostQuiesce(VOID);
STATIC VOID EFIAPI Pad2UsbPowerWatch(EFI_EVENT Event,VOID *Context) {
 (VOID)Event;(VOID)Context;
 if(!mPad2UsbPower.Started||!mPad2UsbPower.Powered||mPad2UsbPower.WatchError)return;
 UINT32 Known=0,Requested=0,Result=0;EFI_STATUS S=Pad2UsbPowerSource(&Known,&Requested);
 if(S==EFI_SUCCESS&&Known&&!Requested){S=Pad2UsbPowerRequest(Pad2UpBoost,TRUE,0,&Result);if(S==EFI_SUCCESS)mPad2UsbPower.Powered=FALSE;}
 if(S!=EFI_SUCCESS)mPad2UsbPower.WatchError=EFI_ERROR(S)?S:EFI_DEVICE_ERROR;
}
STATIC VOID Pad2UsbPowerRedetect(CONST CHAR16 *When) {
 UINT32 Value=0,Before=0,After=0,Cid=0;CHAR16 Text[112];
 Pad2UsbPowerRequire(L"Read Type-C role before re-detection",Pad2UsbPowerRequest(Pad2UpTypeC,FALSE,0,&Before));
 Pad2UsbPowerRequire(L"Read Type-C connection status",Pad2UsbPowerRequest(Pad2UpCid,FALSE,0,&Cid));
 Pad2UsbPowerRequire(L"Detach Type-C for a fresh attach (sink only)",Pad2UsbPowerRequest(Pad2UpTypeC,TRUE,1,&Value));
 gBS->Stall(500000);
 Pad2UsbPowerRequire(L"Return Type-C to dual-role detection",Pad2UsbPowerRequest(Pad2UpTypeC,TRUE,0,&Value));
 Pad2UsbPowerRequire(L"Read back Type-C dual-role mode",Pad2UsbPowerRequest(Pad2UpTypeC,FALSE,0,&After));
 UINT32 First=After;
 if(After!=0){
  /* d17: a drive plugged in during the half second left the read-back at 1 (sink only);
   * the charger may still be handling the attach. Wait, then send stock's dual-role value
   * once more. Still not dual-role: stop, as before. */
  gBS->Stall(200000);
  Pad2UsbPowerRequire(L"Return Type-C to dual-role again (one retry)",Pad2UsbPowerRequest(Pad2UpTypeC,TRUE,0,&Value));
  Pad2UsbPowerRequire(L"Read back Type-C dual-role mode after the retry",Pad2UsbPowerRequest(Pad2UpTypeC,FALSE,0,&After));
 }
 UnicodeSPrint(Text,sizeof(Text),L"Type-C %s: role %u -> %u (first read %u), connection 0x%x\r\n",When,Before,After,First,Cid);Pad2Message(Text);
 if(After!=0)Pad2UsbPowerRequire(L"Type-C did not return to dual-role",EFI_DEVICE_ERROR);
}
STATIC VOID Pad2UsbPowerRelease(VOID);
#ifdef PAD2_STOCK_UFS
/* Daily menu: hot-plug. After "Removable disks" the session stays up while the menu
 * is shown. Pad2UsbPlug.h decides; Pad2UsbPlugService runs it from the menu loop at
 * TPL_APPLICATION (the charger request gate admits ordinary requests only there), so
 * policy, transport and disk scans share one thread and at most one action is ever
 * outstanding. The 100 ms timer does only what the gate allows from a callback: while
 * a USB application owns the foreground, it cuts drive power on withdrawal. */
#include "Pad2UsbPlug.h"
/* Real time after each blocking request, so deadlines are judged by completion time.
 * Host tests define their own clock. */
/* Counter ticks to ms without overflowing the product. */
STATIC UINT64 Pad2UsbPlugCounterMs(UINT64 Ticks,UINT64 Hz) {
 return Hz?(Ticks/Hz)*1000+(Ticks%Hz)*1000/Hz:0;
}
#ifndef Pad2UsbPlugClockMs
#define Pad2UsbPlugClockMs() Pad2UsbPlugCounterMs(ChCounter(),ChFrequency())
#endif
STATIC PAD2_USB_PLUG mPad2UsbPlug;
STATIC BOOLEAN mPad2UsbPlugClocked;          /* policy restarted at the first armed call */
STATIC UINT64 mPad2UsbPlugLastMs;           /* last service tick, real time */
STATIC BOOLEAN mPad2UsbPlugRescan;          /* policy asked for a scan */
STATIC BOOLEAN mPad2UsbExternalPower;      /* start refused: a cable supplies power */
STATIC volatile BOOLEAN mPad2UsbPlugArmed; /* set once the host stack and handoff are up */
STATIC volatile BOOLEAN mPad2UsbPlugChild; /* a USB application owns the foreground */
STATIC volatile BOOLEAN mPad2UsbPlugTimerCut; /* the timer cut power during a child */
/* Diagnostic session log (gate r6 builds only): charger notices from the gate's ring
 * plus the policy's own state changes, timestamped in ms since the session started.
 * The newest PAD2_USB_LOG entries are kept; the menu shows them before an OS starts
 * and passes them to Linux on the command line. Changes no decision. */
#ifdef PAD2_USB_PMIC_EVENTS_RVA
#define PAD2_USB_LOG 96
STATIC struct { UINT32 Ms; CHAR8 Kind; UINT64 Value; } mPad2UsbLog[PAD2_USB_LOG];
STATIC UINTN mPad2UsbLogCount;          /* entries ever added */
STATIC UINT64 mPad2UsbLogStart;         /* ms at session start */
STATIC UINT64 mPad2UsbLogSeq;           /* gate records already taken */
STATIC UINT32 mPad2UsbLogLast[4]={~0u,~0u,~0u,~0u}; /* phase, source, powered, disks */
STATIC VOID Pad2UsbLogAdd(CHAR8 Kind,UINT64 Value) {
 EFI_TPL Old=gBS->RaiseTPL(TPL_NOTIFY); /* the child-time timer adds too */
 UINT64 Now=Pad2UsbPlugClockMs();
 UINTN I=mPad2UsbLogCount++%PAD2_USB_LOG;
 mPad2UsbLog[I].Ms=(UINT32)(Now-mPad2UsbLogStart);mPad2UsbLog[I].Kind=Kind;mPad2UsbLog[I].Value=Value;
 gBS->RestoreTPL(Old);
}
/* Take new gate records. Pure memory read in the gate: safe from the timer. */
STATIC VOID Pad2UsbLogGate(VOID) {
 if(!mPad2UsbPower.PmicBase)return;
 UINT64 D[34];
 EFI_TPL Old=gBS->RaiseTPL(TPL_NOTIFY);
 EFI_STATUS S=((EFI_STATUS(EFIAPI *)(UINT64 *))(UINTN)(mPad2UsbPower.PmicBase+PAD2_USB_PMIC_EVENTS_RVA))(D);
 if(S==EFI_SUCCESS&&D[0]==0x5041443255504556ULL&&D[1]!=mPad2UsbLogSeq){
  UINT64 From=mPad2UsbLogSeq;
  if(D[1]-From>32){Pad2UsbLogAdd('x',D[1]-From-32);From=D[1]-32;} /* lost to the ring */
  for(UINT64 Q=From;Q<D[1];++Q)Pad2UsbLogAdd('n',D[2+Q%32]);
  mPad2UsbLogSeq=D[1];
 }
 gBS->RestoreTPL(Old);
}
STATIC VOID Pad2UsbLogState(UINT32 Known,UINT32 Requested) {
 UINT32 Now[4]={(UINT32)mPad2UsbPlug.Phase,Known*2+Requested,mPad2UsbPower.Powered?1u:0u,mPad2UsbPlug.Disks};
 STATIC CONST CHAR8 Kinds[4]={'p','s','w','d'};
 for(UINTN I=0;I<4;++I)if(Now[I]!=mPad2UsbLogLast[I]){mPad2UsbLogLast[I]=Now[I];Pad2UsbLogAdd(Kinds[I],Now[I]);}
}
/* One token per entry: <ds>.<kind><value>, ds = tenths of a second. Gate notices are
 * n<disposition>/<bytes>/<opcode>/<word3>, all hex. Returns the characters written. */
STATIC UINTN Pad2UsbLogToken(UINTN I,CHAR8 *Out,UINTN Size) {
 UINTN E=I%PAD2_USB_LOG;UINT64 V=mPad2UsbLog[E].Value;
 if(mPad2UsbLog[E].Kind=='n')
  return AsciiSPrint(Out,Size,"%u.n%x/%x/%x/%x",mPad2UsbLog[E].Ms/100,(UINT32)(V>>56),(UINT32)((V>>48)&0xff),(UINT32)((V>>32)&0xffff),(UINT32)V);
 return AsciiSPrint(Out,Size,"%u.%c%lx",mPad2UsbLog[E].Ms/100,mPad2UsbLog[E].Kind,V);
}
#define PAD2_USB_LOG_ADD(K,V) Pad2UsbLogAdd((K),(V))
#define PAD2_USB_LOG_GATE() Pad2UsbLogGate()
#define PAD2_USB_LOG_STATE(K,R) Pad2UsbLogState((K),(R))
#else
#define PAD2_USB_LOG_ADD(K,V) ((VOID)0)
#define PAD2_USB_LOG_GATE() ((VOID)0)
#define PAD2_USB_LOG_STATE(K,R) ((VOID)0)
#endif
/* Try once to leave the drive unpowered (a boost-off write is admitted at any TPL). */
STATIC VOID Pad2UsbPlugSafeOff(VOID) {
 UINT32 V=0;
 if(mPad2UsbPower.Powered&&Pad2UsbPowerRequest(Pad2UpBoost,TRUE,0,&V)==EFI_SUCCESS)mPad2UsbPower.Powered=FALSE;
}
STATIC VOID Pad2UsbPlugRun(PAD2_PLUG_EVENT E,UINT64 Now) {
 PAD2_PLUG_ACTION A=Pad2UsbPlugStep(&mPad2UsbPlug,E,Now);
 for(UINTN Guard=0;Guard<8&&A!=Pad2PlugNone;++Guard){
  PAD2_PLUG_EVENT R={0};UINT32 V=0;EFI_STATUS S;
  switch(A){
  case Pad2PlugReadVbus: S=Pad2UsbPowerRequest(Pad2UpVoltage,FALSE,0,&V);R.Kind=Pad2PlugVbusRead;R.Microvolts=V;break;
  case Pad2PlugSetLimit500mA:
   S=Pad2UsbPowerRequest(Pad2UpCurrent,TRUE,500,&V);
   if(S==EFI_SUCCESS){ /* re-sample the grant right before the policy may enable boost */
    UINT32 Known=0,Requested=0;EFI_STATUS Q=Pad2UsbPowerSource(&Known,&Requested);
    if(Q!=EFI_SUCCESS){mPad2UsbPower.WatchError=EFI_ERROR(Q)?Q:EFI_DEVICE_ERROR;return;}
    PAD2_PLUG_EVENT G={0};G.Kind=Pad2PlugSourceUpdate;G.Known=Known;G.Requested=Requested;
    Now=Pad2UsbPlugClockMs();
    if(Pad2UsbPlugStep(&mPad2UsbPlug,G,Now)!=Pad2PlugNone){mPad2UsbPower.WatchError=EFI_DEVICE_ERROR;return;}
   }
   R.Kind=Pad2PlugLimitDone;break;
  case Pad2PlugBoostOn: mPad2UsbPower.Powered=TRUE;S=Pad2UsbPowerRequest(Pad2UpBoost,TRUE,1,&V);R.Kind=Pad2PlugBoostDone;break;
  case Pad2PlugBoostOff:
   /* Powered is cleared only by a confirmed off write: a repeat off (the replay of a
    * timer cut) is answered locally, so it cannot fail or poison the transport. */
   S=mPad2UsbPower.Powered?Pad2UsbPowerRequest(Pad2UpBoost,TRUE,0,&V):EFI_SUCCESS;
   R.Kind=Pad2PlugBoostDone;if(S==EFI_SUCCESS)mPad2UsbPower.Powered=FALSE;break;
  case Pad2PlugRescan: mPad2UsbPlugRescan=TRUE;return;
  default: return; /* Fault: latched in the policy, reported by the caller */
  }
  R.Ok=S==EFI_SUCCESS;
  Now=Pad2UsbPlugClockMs();
  A=Pad2UsbPlugStep(&mPad2UsbPlug,R,Now);
 }
 if(A!=Pad2PlugNone&&A!=Pad2PlugRescan&&A!=Pad2PlugFault)mPad2UsbPower.WatchError=EFI_DEVICE_ERROR; /* runaway */
}
STATIC VOID Pad2UsbPlugCheckFault(VOID) {
 if(mPad2UsbPlug.Phase==Pad2PlugFailed||mPad2UsbPower.WatchError){
  if(!mPad2UsbPower.WatchError)mPad2UsbPower.WatchError=EFI_DEVICE_ERROR;
  Pad2UsbPlugSafeOff();
 }
}
/* Menu loop, TPL_APPLICATION, every pass: run the policy every 100 ms of real time. */
STATIC VOID Pad2UsbPlugService(UINT64 NowMs) {
 if(!mPad2UsbPower.Started||!mPad2UsbPlugArmed||mPad2UsbPower.WatchError)return;
 if(!mPad2UsbPlugClocked){
  /* Start the policy's clock now: Begin ran before the host stack, at time zero. */
#ifdef PAD2_USB_PMIC_EVENTS_RVA
  mPad2UsbLogStart=NowMs;Pad2UsbLogAdd('b',0);
#endif
  PAD2_USB_LOG_GATE(); /* notices since the subscription, now with a clock */
  mPad2UsbPlugClocked=TRUE;mPad2UsbPlug=(PAD2_USB_PLUG){0};mPad2UsbPlugRescan=FALSE;mPad2UsbPlugLastMs=NowMs;
  PAD2_PLUG_EVENT B={0};B.Kind=Pad2PlugBegin;Pad2UsbPlugStep(&mPad2UsbPlug,B,NowMs);
  return;
 }
 if(mPad2UsbPlugTimerCut){
  /* Power was cut while an application ran: replay it as the ordinary withdrawal, so
   * the policy issues its own (now harmless) BoostOff, starts the removal debounce and
   * rescans, keeping its attempt count. */
  mPad2UsbPlugTimerCut=FALSE; /* Powered stays FALSE: the cut was confirmed by the timer */
  PAD2_PLUG_EVENT W={0};W.Kind=Pad2PlugSourceUpdate;W.Known=1;W.Requested=0;
  Pad2UsbPlugRun(W,Pad2UsbPlugClockMs());
  Pad2UsbPlugCheckFault();
  if(mPad2UsbPower.WatchError)return;
 }
 if(NowMs-mPad2UsbPlugLastMs<100)return;
 mPad2UsbPlugLastMs=NowMs;
 UINT32 Known=0,Requested=0;EFI_STATUS S=Pad2UsbPowerSource(&Known,&Requested);
 if(S!=EFI_SUCCESS){mPad2UsbPower.WatchError=EFI_ERROR(S)?S:EFI_DEVICE_ERROR;Pad2UsbPlugSafeOff();return;}
 /* Fresh time for every event: a SourceUpdate can run the whole power-on chain. */
 PAD2_USB_LOG_GATE();PAD2_USB_LOG_STATE(Known,Requested);
 PAD2_PLUG_EVENT E={0};E.Kind=Pad2PlugSourceUpdate;E.Known=Known;E.Requested=Requested;Pad2UsbPlugRun(E,Pad2UsbPlugClockMs());
 if(!mPad2UsbPlugRescan&&!mPad2UsbPower.WatchError){E=(PAD2_PLUG_EVENT){0};E.Kind=Pad2PlugTick;Pad2UsbPlugRun(E,Pad2UsbPlugClockMs());}
 Pad2UsbPlugCheckFault();
 PAD2_USB_LOG_STATE(Known,Requested);
 if(mPad2UsbPower.WatchError)PAD2_USB_LOG_ADD('f',(UINT32)mPad2UsbPower.WatchError);
}
/* Menu loop: report a completed scan the policy asked for. */
STATIC VOID Pad2UsbPlugScanned(UINTN Disks,UINT64 NowMs) {
 if(!mPad2UsbPlugRescan)return;
 mPad2UsbPlugRescan=FALSE;
 PAD2_USB_LOG_ADD('r',Disks);
 (VOID)NowMs; /* a scan takes time: use the clock at completion */
 PAD2_PLUG_EVENT E={0};E.Kind=Pad2PlugScanDone;E.Disks=(UINT32)Disks;E.Ok=TRUE;Pad2UsbPlugRun(E,Pad2UsbPlugClockMs());
 Pad2UsbPlugCheckFault();
}
/* 100 ms timer, TPL_CALLBACK. Only while a USB application runs (no menu loop):
 * withdrawal cuts power, as the qualified one-shot session did. */
STATIC VOID EFIAPI Pad2UsbPlugWatch(EFI_EVENT Event,VOID *Context) {
 (VOID)Event;(VOID)Context;
 if(!mPad2UsbPower.Started||!mPad2UsbPlugArmed||!mPad2UsbPlugChild||!mPad2UsbPower.Powered||mPad2UsbPower.WatchError)return;
 UINT32 Known=0,Requested=0;EFI_STATUS S=Pad2UsbPowerSource(&Known,&Requested);
 PAD2_USB_LOG_GATE();
 if(S!=EFI_SUCCESS){mPad2UsbPower.WatchError=EFI_ERROR(S)?S:EFI_DEVICE_ERROR;Pad2UsbPlugSafeOff();return;}
#ifdef PAD2_USB_PMIC_EVENTS_RVA
 {STATIC UINT32 Last=~0u;if(Known*2+Requested!=Last){Last=Known*2+Requested;Pad2UsbLogAdd('t',Last);}}
#endif
 if(Known&&!Requested){
  UINT32 V=0;S=Pad2UsbPowerRequest(Pad2UpBoost,TRUE,0,&V);
  if(S==EFI_SUCCESS){mPad2UsbPower.Powered=FALSE;mPad2UsbPlugTimerCut=TRUE;}
  else mPad2UsbPower.WatchError=EFI_ERROR(S)?S:EFI_DEVICE_ERROR;
 }
}
#endif
/* Returns FALSE when no drive asked for power: the session is then fully undone and
 * the menu may continue (R29). Every other failure stays terminal. */
STATIC BOOLEAN Pad2UsbPowerBegin(VOID) {
 UINT32 Value=0,Known=0,Requested=0;
 Pad2UsbPowerRequire(L"Qualify native USB power and cleanup services",Pad2UsbPowerFind());
 Pad2UsbPowerRequire(L"Own a fresh ADSP proxy session",Pad2UsbPowerProxyArm());
 Pad2UsbPowerFirmwareStart(); /* qualified source, reservations, PMIC01->00, PAS, channel */
 mPad2UsbPower.Started=TRUE;
#ifdef PAD2_DSP_STOP_HANDSHAKE
 Pad2Message(L"Preparing a fresh, polled DSP stop channel...\r\n");
 Pad2UsbPowerRequire(L"Prepare owned orderly DSP stop channel; reset required",Pad2DspStart());
#endif
 Pad2UsbPowerRequire(L"Verify native ADSP callback ownership",Pad2UsbPowerProxyStatus());
 Pad2UsbPowerRequire(L"Check USB voltage before supplying power",Pad2UsbPowerRequest(Pad2UpVoltage,FALSE,0,&Value));
 if(Value>800000){
#ifdef PAD2_STOCK_UFS
  mPad2UsbExternalPower=TRUE;Pad2UsbPowerRelease();return FALSE;
#else
  Pad2UsbPowerRequire(L"External USB power present; use an unpowered drive",EFI_ACCESS_DENIED);
#endif
 }
 Pad2UsbPowerRequire(L"Subscribe to USB source-role notifications",Pad2UsbPowerRequest(Pad2UpSubscribe,FALSE,0,&Value));
 Pad2UsbPowerRequire(L"Save Type-C port role",Pad2UsbPowerRequest(Pad2UpTypeC,FALSE,0,&Value));
 if(Value>3)Pad2UsbPowerRequire(L"Unknown Type-C role; no role change allowed",EFI_UNSUPPORTED);
 mPad2UsbPower.PriorRole=Value;
 Pad2UsbPowerRequire(L"Take application control of USB power",Pad2UsbPowerRequest(Pad2UpApControl,TRUE,1,&Value));
 /* R28: the charger reports a sink only when it sees it attach, and a drive that was
  * connected before ADSP started is never announced. Detach in software, then return
  * to dual-role so the charger sees a fresh attach. Both role values are ones stock
  * sends: 1 (sink only, its water-inlet handler) and 0 (dual-role, its shutdown). */
 Pad2UsbPowerRedetect(L"start");
 mPad2UsbPower.RoleChanged=TRUE;
#ifdef PAD2_STOCK_UFS
 mPad2UsbPlug=(PAD2_USB_PLUG){0};mPad2UsbPlugLastMs=0;mPad2UsbPlugRescan=FALSE;mPad2UsbPlugArmed=FALSE;mPad2UsbPlugChild=FALSE;mPad2UsbPlugTimerCut=FALSE;mPad2UsbPlugClocked=FALSE;
 {PAD2_PLUG_EVENT E={0};E.Kind=Pad2PlugBegin;Pad2UsbPlugStep(&mPad2UsbPlug,E,0);}
 Pad2UsbPowerRequire(L"Create USB hot-plug monitor",gBS->CreateEvent(EVT_TIMER|EVT_NOTIFY_SIGNAL,TPL_CALLBACK,Pad2UsbPlugWatch,NULL,&mPad2UsbPower.Watch));
 Pad2UsbPowerRequire(L"Start USB hot-plug monitor",gBS->SetTimer(mPad2UsbPower.Watch,TimerPeriodic,1000000));
 (VOID)Known;(VOID)Requested;
 return TRUE;
#endif
 Pad2Message(L"Connect the USB drive now, or leave it connected.\r\n");
 for(UINTN I=0;I<3000;++I){Pad2UsbPowerRequire(L"Wait for charging firmware USB source role",Pad2UsbPowerSource(&Known,&Requested));if(Known&&Requested)break;gBS->Stall(10000);}
 if(!Known||!Requested){
  Pad2Message(L"No USB drive connected. Turning USB off...\r\n");
  Pad2UsbPowerRelease();
  return FALSE;
 }
 Pad2UsbPowerRequire(L"Set conservative 500 mA USB limit",Pad2UsbPowerRequest(Pad2UpCurrent,TRUE,500,&Value));
 Pad2UsbPowerRequire(L"Recheck USB source-role permission",Pad2UsbPowerSource(&Known,&Requested));
 if(!Known||!Requested)Pad2UsbPowerRequire(L"USB source role withdrawn",EFI_ACCESS_DENIED);
 Pad2UsbPowerRequire(L"Enable USB drive power",Pad2UsbPowerRequest(Pad2UpBoost,TRUE,1,&Value));mPad2UsbPower.Powered=TRUE;
 BOOLEAN VoltageReady=FALSE;
 for(UINTN I=0;I<20;++I){Pad2UsbPowerRequire(L"Verify USB supply voltage",Pad2UsbPowerRequest(Pad2UpVoltage,FALSE,0,&Value));
  if(Value>=4400000&&Value<=5500000){VoltageReady=TRUE;break;}gBS->Stall(50000);}
 if(!VoltageReady)Pad2UsbPowerRequire(L"USB supply did not reach its valid 5 V range",EFI_DEVICE_ERROR);
 Pad2UsbPowerRequire(L"Create USB source-role monitor",gBS->CreateEvent(EVT_TIMER|EVT_NOTIFY_SIGNAL,TPL_CALLBACK,Pad2UsbPowerWatch,NULL,&mPad2UsbPower.Watch));
 Pad2UsbPowerRequire(L"Start USB source-role monitor",gBS->SetTimer(mPad2UsbPower.Watch,TimerPeriodic,1000000));
 Pad2Message(L"USB drive power verified. Starting standard USB drivers...\r\n");
 return TRUE;
}
/* Shared tail: Type-C re-detect to dual-role, close the channel, stop ADSP, restore
 * OS mode. Drive power must already be off and the host quiesced or never started. */
STATIC VOID Pad2UsbPowerRelease(VOID) {
 EFI_STATUS S;
 /* R28: leave the port as stock shutdown does (dual-role) after a fresh detach, so the
  * next OS sees a clean attach for whatever is plugged in, rather than a stale state. */
 if(mPad2UsbPower.RoleChanged){Pad2Message(L"USB cleanup: resetting Type-C detection...\r\n");Pad2UsbPowerRedetect(L"cleanup");mPad2UsbPower.RoleChanged=FALSE;}
 Pad2Message(L"USB cleanup: closing charging channel...\r\n");
 S=Pad2UsbPowerChannelClose();Pad2UsbPowerRequire(L"Close charging channel before firmware stop",S);
 Pad2Message(L"USB cleanup: charging channel closed; stopping ADSP...\r\n");
 S=Pad2UsbPowerFirmwareStop();
 Pad2UsbPowerRequire(L"Checked ADSP firmware shutdown",S);
 Pad2Message(L"USB cleanup: ADSP stopped; restoring OS mode...\r\n");
 UINTN Step=0;S=Pad2UsbPowerOsRestore(&Step);
 if(S!=EFI_SUCCESS){CHAR16 Text[96];UnicodeSPrint(Text,sizeof(Text),L"OS-mode restore check %u\r\n",(UINT32)Step);Pad2Message(Text);}
 Pad2UsbPowerRequire(L"Restore and verify normal OS mode",S);
 Pad2Message(L"USB cleanup complete.\r\n");
 mPad2UsbPower.Started=FALSE;
}
STATIC EFI_STATUS EFIAPI Pad2UsbPowerCleanup(VOID *Context) {
 (VOID)Context;UINT32 Value=0;EFI_STATUS S;
 if(!mPad2UsbPower.Started)return EFI_SUCCESS;
 if(mPad2UsbPower.Watch){
  S=gBS->SetTimer(mPad2UsbPower.Watch,TimerCancel,0);
#ifdef PAD2_STOCK_UFS
  mPad2UsbPlugArmed=FALSE; /* the timer is inert from here even if cancel failed */
  if(S!=EFI_SUCCESS)Pad2UsbPlugSafeOff();
#endif
  Pad2UsbPowerRequire(L"Stop USB source-role monitor",S);
#ifdef PAD2_STOCK_UFS
  {PAD2_PLUG_EVENT E={0};E.Kind=Pad2PlugEnd;(VOID)Pad2UsbPlugStep(&mPad2UsbPlug,E,mPad2UsbPlugLastMs);}
#endif
  S=gBS->CloseEvent(mPad2UsbPower.Watch);
#ifdef PAD2_STOCK_UFS
  if(S!=EFI_SUCCESS)Pad2UsbPlugSafeOff();
#endif
  Pad2UsbPowerRequire(L"Close USB source-role monitor",S);mPad2UsbPower.Watch=NULL;
 }
#ifdef PAD2_STOCK_UFS
 if(mPad2UsbPower.WatchError)Pad2UsbPlugSafeOff(); /* power off before reporting the fault */
#endif
 Pad2UsbPowerRequire(L"Verify USB monitor remained healthy",mPad2UsbPower.WatchError);
 S=Pad2UsbHostQuiesce();
#ifdef PAD2_STOCK_UFS
 if(S!=EFI_SUCCESS)Pad2UsbPlugSafeOff(); /* power off before reporting the failure */
#endif
 Pad2UsbPowerRequire(L"Quiesce USB controller and storage",S);
 Pad2Message(L"USB cleanup: disabling drive power...\r\n");
 Pad2UsbPowerRequire(L"Disable USB drive power",Pad2UsbPowerRequest(Pad2UpBoost,TRUE,0,&Value));mPad2UsbPower.Powered=FALSE;
 Pad2Message(L"USB cleanup: drive power disabled.\r\n");
 Pad2UsbPowerRelease();
 Pad2Message(L"Requesting a fresh OS memory map.\r\n");
 return EFI_SUCCESS;
}


#endif

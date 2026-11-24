/* Run the production shutdown preparation AND menu power action. Only native
 * operations, Boot Services, console and the final reset are modeled. */
#include <Uefi.h>
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#define CopyMem memcpy
#define CompareMem memcmp
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;
static EFI_RUNTIME_SERVICES Runtime,*gRT=&Runtime;
static UINT8 Image[0xf000];
static struct {
 UINT64 *Pmic;UINT8 *PmicBase;EFI_EVENT Watch;EFI_STATUS WatchError;
 UINT32 PriorRole;BOOLEAN Started,Powered,RoleChanged;
} mPad2UsbPower;
static BOOLEAN mPad2UsbCleaning,mPad2UsbHostActive,mPad2UsbHostAttempted,mPad2UsbExitArmed;
static EFI_HANDLE mPad2UsbChannelImage;
static EFI_EXIT_BOOT_SERVICES mPad2UsbOriginalExit;
static jmp_buf End;
static unsigned Log[32],Count,FailAt,Stops,Offs,Reports,Messages,Screens,ChildReturned;
static EFI_TPL Tpl;static EFI_STATUS Error,StopStatus;
static unsigned Mode;
static unsigned SubmitReports;
#ifdef PAD2_ANDROID_ROLE_SHUTDOWN
static UINT32 RoleBefore,RoleAfter;static unsigned RoleReads;
static VOID Pad2UsbPowerExplain(VOID){Reports++;}
#endif
enum {Find=1,Arm,Firmware,Proxy,Timer,Close,Quiesce,Boost,Role,Disarm,Notify,Stall,Reset,RoleRead,Capture0,Capture1,Capture2,Capture3,Report};
static EFI_STATUS step(unsigned tag){assert(Count<32);Log[Count++]=tag;return Count==FailAt?Error:EFI_SUCCESS;}
static VOID Pad2Message(CONST CHAR16 *s){(void)s;Messages++;}
static UINTN UnicodeSPrint(CHAR16 *s,UINTN n,CONST CHAR16 *fmt,...){(void)fmt;assert(n>=2);s[0]=0;return 0;}
static VOID Pad2DiagnosticScreen(VOID){Screens++;}
static VOID Pad2Stop(CHAR16 *s,EFI_STATUS status){(void)s;Stops++;StopStatus=status;assert(EFI_ERROR(status));longjmp(End,1);}
static EFI_TPL EFIAPI raise(EFI_TPL level){EFI_TPL old=Tpl;assert(level>=old);Tpl=level;return old;}
static VOID EFIAPI restore(EFI_TPL level){assert(level<=Tpl);Tpl=level;}
static EFI_STATUS EFIAPI coreExit(EFI_HANDLE h,UINTN k){(void)h;(void)k;assert(0);return EFI_ABORTED;}
static EFI_STATUS EFIAPI Pad2UsbExit(EFI_HANDLE h,UINTN k){(void)h;(void)k;assert(0);return EFI_ABORTED;}
static EFI_STATUS Pad2UsbPowerFind(VOID){assert(!mPad2UsbHostActive);return step(Find);}
static EFI_STATUS Pad2UsbPowerProxyArm(VOID){return step(Arm);}
static VOID Pad2UsbPowerFirmwareStart(VOID){EFI_STATUS s=step(Firmware);if(s)Pad2Stop(L"Firmware",s);mPad2UsbChannelImage=(VOID *)2;}
static EFI_STATUS Pad2UsbPowerProxyStatus(VOID){assert(mPad2UsbPower.Started);return step(Proxy);}
static EFI_STATUS EFIAPI timer(EFI_EVENT e,EFI_TIMER_DELAY delay,UINT64 ticks){assert(e==(VOID *)1&&delay==TimerCancel&&!ticks);return step(Timer);}
static EFI_STATUS EFIAPI closeEvent(EFI_EVENT e){assert(e==(VOID *)1);return step(Close);}
static EFI_STATUS Pad2UsbHostQuiesce(VOID){assert(!mPad2UsbPower.Watch&&mPad2UsbHostActive);EFI_STATUS s=step(Quiesce);if(!s)mPad2UsbHostActive=FALSE;return s;}
static EFI_STATUS Pad2UsbPowerRequest(unsigned property,BOOLEAN set,UINT32 value,UINT32 *result){
#ifdef PAD2_ANDROID_ROLE_SHUTDOWN
 assert(!mPad2UsbHostActive&&!mPad2UsbPower.Watch&&Tpl==TPL_APPLICATION);
 assert(property==6&&!value);
 if(!set)*result=RoleReads++==0?RoleBefore:RoleAfter;
 else *result=0;
 return step(set?Role:RoleRead);
#else
 assert(set&&!mPad2UsbHostActive&&!mPad2UsbPower.Watch);*result=0;
 assert(property==4||property==6);assert(property==4?!value:value==0); /* R28: dual-role, as stock shutdown */
 return step(property==4?Boost:Role);
#endif
}
static VOID Pad2UsbDisarm(VOID){assert(!mPad2UsbHostActive&&!mPad2UsbPower.Powered&&!mPad2UsbPower.RoleChanged);EFI_STATUS s=step(Disarm);if(s)Pad2Stop(L"Disarm",s);Boot.ExitBootServices=mPad2UsbOriginalExit;mPad2UsbExitArmed=FALSE;}
static EFI_STATUS send(UINT64 *p){assert(p==mPad2UsbPower.Pmic&&Tpl==TPL_NOTIFY&&mPad2UsbPower.Started&&!mPad2UsbHostActive&&!mPad2UsbPower.Powered&&!mPad2UsbExitArmed);return step(Notify);}
static EFI_STATUS snapshot(UINT8 *b,UINT64 *d){assert(b==Image&&Tpl==TPL_APPLICATION);Reports++;memset(d,0,160);d[0]=Mode==12?0:0x5041443253443031ULL;d[1]=6;d[17]=Error;return Mode==13?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS submit_snapshot(UINT8 *b,UINT64 *d){assert(b==Image&&Tpl==TPL_APPLICATION);SubmitReports++;memset(d,0,64);d[0]=Mode==15?0:0x5041443253533031ULL;return Mode==16?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI stall(UINTN n){assert(Tpl==TPL_APPLICATION&&n==1000000&&Count);
#ifdef PAD2_ANDROID_ROLE_SHUTDOWN
 assert(Log[Count-1]==Proxy);
#else
 assert(Log[Count-1]==Notify);
#endif
 return step(Stall);}
static VOID EFIAPI reset(EFI_RESET_TYPE type,EFI_STATUS status,UINTN n,VOID *data){assert(!status&&!n&&!data&&Tpl==TPL_APPLICATION);if(Mode==14)assert(type==EfiResetCold&&ChildReturned==1&&!Count);else assert(type==EfiResetShutdown&&Count&&Log[Count-1]==Stall);step(Reset);Offs++;if(Mode!=11)longjmp(End,2);}
static VOID Pad2UsbChildReturned(VOID){ChildReturned++;assert(Mode==14);}
#define PAD2_USB_FIRMWARE 1
#define PAD2_USB_PMIC_SHUTDOWN_DIAGNOSTICS_RVA 55452
#define PAD2_USB_PMIC_SHUTDOWN_SUBMIT_DIAGNOSTICS_RVA 55760
#define PAD2_USB_PMIC_RX_BRANCH 0x14002fd6
static UINT8 mPad2ShutdownNotifyCode[32]={1,2,3,4};
static UINT8 mPad2ShutdownDiagnosticsCode[32]={5,6,7,8};
static UINT8 mPad2ShutdownSubmitCode[32]={9,10,11,12};
#define PAD2_SHUTDOWN_SNAPSHOT(B,D) snapshot(B,D)
#define PAD2_SHUTDOWN_SEND(P) send(P)
#define PAD2_SHUTDOWN_SUBMIT_SNAPSHOT(B,D) submit_snapshot(B,D)
#define Pad2UpBoost 4
#define Pad2UpTypeC 6
#ifdef PAD2_SHUTDOWN_STATE_AUDIT
#define PAD2_STATE_AUDIT_CALLBACKS_EXTERNAL 1
static EFI_STATUS Pad2StateCapture(UINTN Phase){assert(Phase<4&&Tpl==TPL_APPLICATION);return step(Capture0+(unsigned)Phase);}
static VOID Pad2StateReport(VOID){assert(Tpl==TPL_APPLICATION);step(Report);if(Mode!=17)longjmp(End,3);}
static BOOLEAN Pad2StateCaptureFailed(VOID){return Count&&Log[Count-1]>=Capture0&&Log[Count-1]<=Capture3;}
static VOID Pad2StateSummary(VOID){Messages++;}
static VOID Pad2StateExplainCaptureFailure(VOID){Messages++;}
static VOID AuditStop(CHAR16 *Where,EFI_STATUS Status){Pad2Stop(Where,EFI_ERROR(Status)?Status:EFI_DEVICE_ERROR);}
#endif
/* The daily menu's Fastboot action (v49+) writes a PMIC restart reason; not under test here. */
#define PAD2_REBOOT_REASON_H 1
static EFI_STATUS Pad2SetRebootReasonBootloader(VOID){return EFI_SUCCESS;}
#include "../storage/Pad2PowerActions.h"

static VOID init(unsigned active){
 memset(&Boot,0,sizeof(Boot));memset(&Runtime,0,sizeof(Runtime));memset(Image,0,sizeof(Image));memset(&mPad2UsbPower,0,sizeof(mPad2UsbPower));
 Boot.RaiseTPL=raise;Boot.RestoreTPL=restore;Boot.SetTimer=timer;Boot.CloseEvent=closeEvent;Boot.Stall=stall;Runtime.ResetSystem=reset;
 mPad2UsbPower.PmicBase=Image;mPad2UsbPower.Pmic=(UINT64 *)(Image+0xb0b8);mPad2UsbPower.Pmic[0]=0x10009;mPad2UsbPower.Pmic[19]=(UINTN)Image+0x1ce0;
 UINT32 branch=PAD2_USB_PMIC_RX_BRANCH;memcpy(Image+0x26b0,&branch,4);
 memcpy(Image+0xd008,mPad2ShutdownNotifyCode,32);memcpy(Image+PAD2_USB_PMIC_SHUTDOWN_DIAGNOSTICS_RVA,mPad2ShutdownDiagnosticsCode,32);
 memcpy(Image+PAD2_USB_PMIC_SHUTDOWN_SUBMIT_DIAGNOSTICS_RVA,mPad2ShutdownSubmitCode,32);
 mPad2UsbHostActive=mPad2UsbHostAttempted=mPad2UsbExitArmed=mPad2UsbPower.Started=active;
 mPad2UsbPower.Powered=mPad2UsbPower.RoleChanged=active;mPad2UsbPower.Watch=active?(VOID *)1:NULL;mPad2UsbPower.PriorRole=active?1:0;
 mPad2UsbChannelImage=active?(VOID *)2:NULL;mPad2UsbOriginalExit=active?coreExit:NULL;Boot.ExitBootServices=active?Pad2UsbExit:coreExit;
 mPad2UsbCleaning=mPad2ShutdownAttempted=mPad2ShutdownIdentity=FALSE;mPad2ShutdownCheck=NULL;mPad2ShutdownStatus=0;
 Count=Stops=Offs=Reports=Messages=Screens=ChildReturned=SubmitReports=0;Tpl=TPL_APPLICATION;
#ifdef PAD2_ANDROID_ROLE_SHUTDOWN
 RoleReads=0;mPad2ShutdownRolePhase=0;mPad2ShutdownRoleBefore=mPad2ShutdownRoleAfter=0;
#endif
}
static unsigned run(VOID){int code=setjmp(End);if(!code){Pad2RunPowerAction(1);assert(0);}return (unsigned)code;}
#ifdef PAD2_SHUTDOWN_STATE_AUDIT
int main(VOID){unsigned Cases=0;(void)stall;(void)snapshot;(void)submit_snapshot;assert(!strcmp(Pad2PowerLabel(1),"Capture shutdown state"));
 Mode=0;FailAt=0;Error=EFI_DEVICE_ERROR;RoleBefore=1;RoleAfter=0;init(0);
 assert(run()==3&&!Offs&&!Stops);
 const unsigned Expected[]={Capture0,Find,Arm,Firmware,Proxy,Capture1,RoleRead,Role,RoleRead,Proxy,Capture2,Notify,Capture3,Report};
 assert(Count==sizeof(Expected)/sizeof(*Expected)&&!memcmp(Log,Expected,sizeof(Expected)));++Cases;
 for(unsigned Failure=1;Failure<14;++Failure)for(unsigned Kind=0;Kind<3;++Kind){
  if(Failure==4&&Kind==2)continue;FailAt=Failure;Error=Kind==0?EFI_DEVICE_ERROR:Kind==1?EFI_COMPROMISED_DATA:EFI_WARN_UNKNOWN_GLYPH;
  init(0);assert(run()==1&&!Offs&&Stops==1&&Count==FailAt&&Tpl==TPL_APPLICATION);++Cases;
 }
 FailAt=0;Mode=17;init(0);assert(run()==1&&!Offs&&StopStatus==EFI_ABORTED&&Log[Count-1]==Report);++Cases;
 Mode=0;init(1);assert(run()==1&&!Count&&!Offs);++Cases;
 printf("PASS: %u terminal state-capture ordering/fault/no-system-off cases\n",Cases);return 0;
}
#elif defined(PAD2_ANDROID_ROLE_SHUTDOWN)
int main(VOID){unsigned cases=0;assert(!strcmp(Pad2PowerLabel(1),"Shut down"));(void)send;Mode=0;Error=EFI_COMPROMISED_DATA;FailAt=0;
 for(RoleBefore=0;RoleBefore<4;RoleBefore++){
  RoleAfter=0;init(0);assert(run()==2&&Offs==1&&!Stops&&Tpl==TPL_APPLICATION);
  const unsigned expected[]={Find,Arm,Firmware,Proxy,RoleRead,Role,RoleRead,Proxy,Stall,Reset};
  assert(Count==sizeof(expected)/sizeof(expected[0])&&!memcmp(Log,expected,sizeof(expected)));
  assert(mPad2ShutdownRolePhase==5&&RoleReads==2);cases++;
 }
 RoleBefore=0;RoleAfter=0;
 for(unsigned failure=1;failure<10;failure++)for(unsigned warning=0;warning<3;warning++){
  if(failure==3&&warning==2)continue; /* native terminal startup stub accepts errors only */
  Error=warning==0?EFI_DEVICE_ERROR:warning==1?EFI_COMPROMISED_DATA:EFI_WARN_UNKNOWN_GLYPH;
  FailAt=failure;init(0);assert(run()==1&&Stops==1&&!Offs&&Count==FailAt&&Tpl==TPL_APPLICATION);cases++;
 }
 FailAt=0;Error=EFI_DEVICE_ERROR;
 RoleBefore=4;init(0);assert(run()==1&&!Offs&&Count==5&&StopStatus==EFI_COMPROMISED_DATA);cases++;
 RoleBefore=0;
 for(RoleAfter=1;RoleAfter<5;RoleAfter++){
  init(0);assert(run()==1&&!Offs&&Count==7&&StopStatus==EFI_COMPROMISED_DATA);cases++;
 }
 RoleAfter=0;init(1);assert(run()==1&&!Count&&!Offs&&StopStatus==EFI_ACCESS_DENIED);cases++;
 init(0);mPad2ShutdownAttempted=TRUE;assert(run()==1&&!Count&&!Offs);cases++;
 init(0);Tpl=TPL_CALLBACK;assert(run()==1&&!Count&&!Offs);cases++;
 init(0);mPad2UsbHostAttempted=TRUE;assert(run()==1&&!Count&&!Offs);cases++;
 init(0);Image[0x26b0]^=1;assert(run()==1&&Count==1&&!Offs);cases++;
 init(0);mPad2UsbPower.Pmic[19]++;assert(run()==1&&Count==1&&!Offs);cases++;
 printf("PASS: %u fresh Android-role shutdown comparison ordering/fault/readback/guard cases\n",cases);
 return 0;
}
#else
int main(int argc,char **argv){unsigned cases=0;Error=EFI_COMPROMISED_DATA;
 for(unsigned active=0;active<2;active++){
  Mode=0;FailAt=0;init(active);assert(run()==2&&Offs==1&&!Stops&&!Reports&&!ChildReturned);unsigned success=Count;cases++;
  const unsigned fresh[]={Find,Arm,Firmware,Proxy,Notify,Stall,Reset};
  const unsigned used[]={Timer,Close,Quiesce,Boost,Role,Disarm,Proxy,Notify,Stall,Reset};
  assert(Count==(active?sizeof(used):sizeof(fresh))/sizeof(unsigned));assert(!memcmp(Log,active?used:fresh,Count*sizeof(unsigned)));
  for(unsigned status=0;status<2;status++)for(FailAt=1;FailAt<success;FailAt++){
   Error=status?EFI_COMPROMISED_DATA:EFI_DEVICE_ERROR;init(active);assert(run()==1&&Stops==1&&!Offs&&Count==FailAt&&!ChildReturned);assert(StopStatus==Error&&Tpl==TPL_APPLICATION);cases++;
  }
 }
 FailAt=0;Error=EFI_DEVICE_ERROR;
 for(Mode=1;Mode<=13;Mode++){
  init(Mode>=4&&Mode<=9);
  if(Mode==1)mPad2UsbHostAttempted=TRUE;
  if(Mode==2)mPad2UsbChannelImage=(VOID *)2;
  if(Mode==3)Tpl=TPL_CALLBACK;
  if(Mode==4)mPad2UsbExitArmed=FALSE;
  if(Mode==5)Boot.ExitBootServices=coreExit;
  if(Mode==6)mPad2UsbOriginalExit=NULL;
  if(Mode==7)mPad2UsbPower.PriorRole=4;
  if(Mode==8)mPad2UsbPower.WatchError=EFI_DEVICE_ERROR;
  if(Mode==9)mPad2UsbCleaning=TRUE;
  if(Mode==10)mPad2UsbPower.Pmic[19]++;
  if(Mode==12||Mode==13)FailAt=5; /* Force notify failure and bad diagnostic output. */
  assert(run()==1&&Stops==1&&!ChildReturned);assert(Offs==(Mode==11));
  if(Mode<8||Mode==9)assert(!Count);
  if(Mode==10)assert(Count==1&&!Reports);
  if(Mode==12||Mode==13)assert(Reports==1);
  FailAt=0;cases++;
 }
 Mode=0;init(0);mPad2ShutdownAttempted=TRUE;assert(run()==1&&!Count&&!Offs);cases++;
 for(unsigned guard=0;guard<16;guard++){
  init(guard>=5);
  if(guard==0)mPad2UsbPower.Pmic[0]++;
  if(guard==1)Image[0x26b0]^=1;
  if(guard==2)mPad2UsbPower.Pmic=NULL;
  if(guard==3)Boot.RaiseTPL=NULL;
  if(guard==4)Boot.RestoreTPL=NULL;
  if(guard==5)mPad2UsbPower.Watch=NULL;
  if(guard==6)mPad2UsbPower.RoleChanged=FALSE;
  if(guard==7)mPad2UsbHostActive=FALSE;
  if(guard==8)mPad2UsbPower.Pmic[19]++;
  if(guard==9)Image[0x26b0]^=1;
  if(guard==10)Image[0xd008]^=1;
  if(guard==11)Image[PAD2_USB_PMIC_SHUTDOWN_DIAGNOSTICS_RVA]^=1;
  if(guard==12)memset(Image+0xd008,0,32);
  if(guard==13)memset(Image+PAD2_USB_PMIC_SHUTDOWN_DIAGNOSTICS_RVA,0,32);
  if(guard==14)Image[PAD2_USB_PMIC_SHUTDOWN_SUBMIT_DIAGNOSTICS_RVA]^=1;
  if(guard==15)memset(Image+PAD2_USB_PMIC_SHUTDOWN_SUBMIT_DIAGNOSTICS_RVA,0,32);
  assert(run()==1&&!Offs&&Stops==1&&Count==(guard<3));cases++;
 }
 init(1);mPad2UsbPower.PriorRole=0; /* R28: prior DRP still re-detected, returns to DRP */
 assert(run()==2&&Offs==1);cases++;
 init(1);mPad2UsbPower.Powered=FALSE;assert(run()==2&&Offs==1);cases++;
 init(0);Error=EFI_WARN_UNKNOWN_GLYPH;FailAt=5;
 assert(run()==1&&!Offs&&StopStatus==EFI_DEVICE_ERROR&&mPad2ShutdownStatus==EFI_WARN_UNKNOWN_GLYPH);FailAt=0;cases++;
 init(0);assert(Pad2RunPowerAction(PAD2_POWER_ACTION_COUNT)==EFI_INVALID_PARAMETER&&!Count);assert(!strcmp(Pad2PowerLabel(1),"Shut down"));cases++;
 Mode=14;init(1);int code=setjmp(End);if(!code){Pad2RunPowerAction(0);assert(0);}assert(code==2&&Offs==1&&ChildReturned==1&&Log[0]==Reset);cases++;
 for(Mode=15;Mode<=16;Mode++){FailAt=5;init(0);assert(run()==1&&Stops==1&&!Offs&&Reports==1&&SubmitReports==1);cases++;}Mode=0;FailAt=0;
 if(argc==3){
  UINT8 native[sizeof(Image)];
  for(unsigned older=0;older<2;older++){
   FILE *f=fopen(argv[older+1],"rb");assert(f);assert(fread(native,1,sizeof(native),f)==sizeof(native));assert(fgetc(f)==EOF);assert(!fclose(f));
   if(!older){memcpy(mPad2ShutdownNotifyCode,native+0xd008,32);memcpy(mPad2ShutdownDiagnosticsCode,native+PAD2_USB_PMIC_SHUTDOWN_DIAGNOSTICS_RVA,32);memcpy(mPad2ShutdownSubmitCode,native+PAD2_USB_PMIC_SHUTDOWN_SUBMIT_DIAGNOSTICS_RVA,32);}
   Mode=0;FailAt=0;init(0);memcpy(Image,native,sizeof(Image));mPad2UsbPower.Pmic[19]=(UINTN)Image+0x1ce0;
   if(!older)assert(run()==2&&Offs==1);
   else assert(run()==1&&!Offs&&StopStatus==EFI_COMPROMISED_DATA&&Count==1&&!Reports);
   cases++;
  }
 }else assert(argc==1);
 printf("PASS: %u production menu shutdown ordering/fault/TPL/identity/report cases\n",cases);
 return 0;
}

#endif

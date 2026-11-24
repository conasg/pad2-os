/* Execute the production lifecycle with failures at every native boundary.
 * The native instruction/relocation tests separately cover these adapters. */
#include <Uefi.h>
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include "Pad2UsbPowerTypes.h"
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;
static jmp_buf Halt;
static unsigned Calls,FailAt,Mode,Stops,Exits,BoostOn,BoostOff,Restores,FirmwareStops,Quiesces,Stalls,SourceCalls,VoltageCalls;
static UINT32 Role=1;static unsigned ZeroWrites;static UINTN Key;static EFI_TPL Priority;
static unsigned Log[4096];
static void Pad2Message(CONST CHAR16 *Text){(void)Text;}
static UINTN UnicodeSPrint(CHAR16 *Text,UINTN Bytes,CONST CHAR16 *Format,...){(void)Format;if(Bytes>=2)Text[0]=0;return 0;}
static void Pad2Stop(CHAR16 *Text,EFI_STATUS Status){(void)Text;assert(EFI_ERROR(Status));Stops++;longjmp(Halt,1);}
#include "Pad2UsbPowerSession.h"
#include "Pad2UsbHandoff.h"
static EFI_STATUS step(unsigned Tag){assert(Calls<4096);Log[Calls++]=Tag;return Calls==FailAt?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS Pad2UsbPowerFind(VOID){return step(1);}
static VOID Pad2UsbPowerRequire(CONST CHAR16 *Check,EFI_STATUS S){mPad2UsbPower.Check=Check;if(S!=EFI_SUCCESS)Pad2Stop((CHAR16 *)Check,EFI_ERROR(S)?S:EFI_DEVICE_ERROR);}
static EFI_STATUS Pad2UsbPowerProxyArm(VOID){return step(2);}
static VOID Pad2UsbPowerFirmwareStart(VOID){Pad2UsbPowerRequire(L"mock native firmware start",step(3));}
static EFI_STATUS Pad2UsbPowerProxyStatus(VOID){return step(4);}
static EFI_STATUS Pad2UsbPowerSource(UINT32 *Known,UINT32 *Requested){SourceCalls++;EFI_STATUS S=step(5);*Known=Mode==2?0:1;*Requested=Mode==3||Mode==4&&SourceCalls>=2||Mode==8?0:1;return S;}
static EFI_STATUS Pad2UsbPowerRequest(PAD2_UP_PROPERTY P,BOOLEAN Set,UINT32 Value,UINT32 *Result){
 EFI_STATUS S=step(100+P*10+Set);*Result=0;if(S)return S;
 if(P==Pad2UpVoltage){assert(!Set);VoltageCalls++;*Result=VoltageCalls==1?(Mode==1?5000000:0):(Mode==5?6000000:5000000);}
 if(P==Pad2UpTypeC&&!Set)*Result=Mode==6?4:Role;
 if(P==Pad2UpTypeC&&Set){assert(Value<=1);if(!Value)ZeroWrites++;Role=(Mode==9||Mode==10&&ZeroWrites==1)&&!Value?1:Value;}
 if(P==Pad2UpBoost&&Set){if(Value){assert(Priority==TPL_APPLICATION);BoostOn++;}else BoostOff++;}
 return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI create(UINT32 Type,EFI_TPL Tpl,EFI_EVENT_NOTIFY Notify,VOID *Context,EFI_EVENT *Event){assert(Type==(EVT_TIMER|EVT_NOTIFY_SIGNAL)&&Tpl==TPL_CALLBACK&&Notify==Pad2UsbPowerWatch&&!Context);EFI_STATUS S=step(6);if(!S)*Event=(VOID *)1;return S;}
static EFI_STATUS EFIAPI timer(EFI_EVENT Event,EFI_TIMER_DELAY Type,UINT64 Time){assert(Event==(VOID *)1);assert((Type==TimerPeriodic&&Time==1000000)||(Type==TimerCancel&&!Time));return step(Type==TimerCancel?7:8);}
static EFI_STATUS EFIAPI closeEvent(EFI_EVENT Event){assert(Event==(VOID *)1);return step(9);}
static EFI_STATUS EFIAPI stall(UINTN Time){assert(Time==10000||Time==50000||Time==200000||Time==500000);Stalls++;return EFI_SUCCESS;}
static EFI_STATUS Pad2UsbHostQuiesce(VOID){assert(mPad2UsbPower.Started&&!mPad2UsbPower.Watch);Quiesces++;Key++;return step(10);}
static EFI_STATUS Pad2UsbPowerChannelClose(VOID){assert(BoostOff==Quiesces&&BoostOff==BoostOn&&!Restores&&!FirmwareStops);return step(11);}
static EFI_STATUS Pad2UsbPowerFirmwareStop(VOID){assert(BoostOff==Quiesces&&BoostOff==BoostOn&&!Restores);FirmwareStops++;return step(12);}
static EFI_STATUS Pad2UsbPowerOsRestore(UINTN *Step){assert(FirmwareStops==1);Restores++;*Step=1;return step(13);}
static EFI_STATUS EFIAPI crc(VOID *Data,UINTN Bytes,UINT32 *Out){assert(Data==gBS&&Bytes==sizeof(Boot));*Out=42;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI exitServices(EFI_HANDLE Image,UINTN MapKey){(void)Image;Exits++;assert(!mPad2UsbPower.Started&&Restores==1);return MapKey==Key?EFI_SUCCESS:EFI_INVALID_PARAMETER;}
static void reset(void){memset(&mPad2UsbPower,0,sizeof(mPad2UsbPower));memset(&Boot,0,sizeof(Boot));ZeroWrites=0;Calls=Stops=Exits=BoostOn=BoostOff=Restores=FirmwareStops=Quiesces=Stalls=SourceCalls=VoltageCalls=0;Role=1;Priority=TPL_APPLICATION;Key=10;
 Boot.CreateEvent=create;Boot.SetTimer=timer;Boot.CloseEvent=closeEvent;Boot.Stall=stall;Boot.CalculateCrc32=crc;Boot.ExitBootServices=exitServices;Boot.Hdr.HeaderSize=sizeof(Boot);
 mPad2UsbOriginalExit=NULL;mPad2UsbCleanup=NULL;mPad2UsbCleanupContext=NULL;mPad2UsbExitArmed=mPad2UsbCleaning=FALSE;
}
int main(void){unsigned Cases=0,SuccessCalls;
 Mode=0;FailAt=0;reset();assert(Pad2UsbPowerBegin());assert(mPad2UsbPower.Started&&BoostOn==1&&mPad2UsbPower.Powered);Pad2UsbPowerCleanup(NULL);assert(Restores==1&&!mPad2UsbPower.Started&&BoostOff==1);SuccessCalls=Calls;
 unsigned Expected[]={1,2,3,4,110,150,160,131,160,170,161,161,160,5,181,5,141,110,6,8,7,9,10,141,160,170,161,161,160,11,12,13};
 assert(SuccessCalls==sizeof(Expected)/sizeof(*Expected)&&!memcmp(Log,Expected,sizeof(Expected)));Cases++;
 for(FailAt=1;FailAt<=SuccessCalls;FailAt++){Mode=0;reset();if(!setjmp(Halt)){Pad2UsbPowerBegin();Pad2UsbPowerCleanup(NULL);assert(0);}assert(Stops==1&&Calls==FailAt);Cases++;}
 FailAt=0;
 for(Mode=2;Mode<=3;Mode++){reset();assert(!Pad2UsbPowerBegin());assert(!Stops&&!BoostOn&&!Quiesces&&FirmwareStops==1&&Restores==1&&!mPad2UsbPower.Started&&!mPad2UsbPower.RoleChanged&&SourceCalls==3000&&Stalls==3002&&Role==0);
  unsigned Tail[]={160,170,161,161,160,11,12,13};assert(!memcmp(Log+Calls-8,Tail,sizeof(Tail)));
  assert(Pad2UsbPowerCleanup(NULL)==EFI_SUCCESS&&FirmwareStops==1);Cases++;}
 for(Mode=2;Mode<=3;Mode++){reset();assert(!Pad2UsbPowerBegin());unsigned Total=Calls;
  /* Any failure while undoing a no-drive session stays terminal. */
  for(FailAt=Total-7;FailAt<=Total;FailAt++){reset();if(!setjmp(Halt)){Pad2UsbPowerBegin();assert(0);}assert(Stops==1&&Calls==FailAt&&!BoostOn);Cases++;}FailAt=0;}
 FailAt=0;
 for(Mode=1;Mode<=6;Mode++){if(Mode==2||Mode==3)continue;reset();if(!setjmp(Halt)){Pad2UsbPowerBegin();assert(0);}assert(Stops==1&&!Restores&&!FirmwareStops&&!Quiesces);if(Mode!=5)assert(!BoostOn);if(Mode==5)assert(VoltageCalls==21&&Stalls==21&&BoostOn==1);Cases++;}
 Mode=9;reset();if(!setjmp(Halt)){Pad2UsbPowerBegin();assert(0);}assert(Stops==1&&!BoostOn&&!SourceCalls&&ZeroWrites==2);Cases++;
 /* d17 race: the first dual-role write is overtaken by an attach; one retry recovers. */
 {Mode=10;reset();assert(Pad2UsbPowerBegin());assert(ZeroWrites==2&&Role==0&&mPad2UsbPower.Started&&mPad2UsbPower.Powered);
  unsigned Begin[]={1,2,3,4,110,150,160,131,160,170,161,161,160,161,160,5};assert(!memcmp(Log,Begin,sizeof(Begin)));
  unsigned Total=Calls;Mode=10;
  /* A failure in either retry step is terminal, with drive power never enabled. */
  for(FailAt=14;FailAt<=15;FailAt++){reset();if(!setjmp(Halt)){Pad2UsbPowerBegin();assert(0);}assert(Stops==1&&Calls==FailAt&&!BoostOn);Cases++;}
  FailAt=0;(void)Total;Cases++;}
 Mode=0;reset();Pad2UsbPowerBegin();Mode=8;Priority=TPL_CALLBACK;Pad2UsbPowerWatch(NULL,NULL);assert(BoostOff==1&&!mPad2UsbPower.Powered&&!mPad2UsbPower.WatchError);Priority=TPL_APPLICATION;Cases++;
 Mode=0;reset();Pad2UsbPowerBegin();FailAt=Calls+1;Priority=TPL_CALLBACK;Pad2UsbPowerWatch(NULL,NULL);assert(mPad2UsbPower.WatchError==EFI_DEVICE_ERROR&&!BoostOff);Priority=TPL_APPLICATION;FailAt=0;if(!setjmp(Halt)){Pad2UsbPowerCleanup(NULL);assert(0);}assert(!Quiesces&&!FirmwareStops&&!Restores);Cases++;
 Mode=0;reset();Pad2UsbPowerBegin();assert(Pad2UsbArmHandoff(Pad2UsbPowerCleanup,NULL)==EFI_SUCCESS);UINTN OldKey=Key;assert(Boot.ExitBootServices(NULL,OldKey)==EFI_INVALID_PARAMETER);assert(!Exits&&Key!=OldKey&&Restores==1&&!mPad2UsbExitArmed);assert(Boot.ExitBootServices(NULL,Key)==EFI_SUCCESS&&Exits==1);Pad2UsbChildReturned();assert(Restores==1);Cases++;
 reset();assert(Pad2UsbPowerCleanup(NULL)==EFI_SUCCESS&&!Calls);Cases++;
 printf("PASS: %u combined production USB power startup/watch/cleanup/EBS cases\n",Cases);
}

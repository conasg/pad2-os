/* Host test of the stock menu hot-plug service and child withdrawal timer. */
#include <Uefi.h>
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include "Pad2UsbPowerTypes.h"
#include "Pad2UsbPlug.h"

static EFI_BOOT_SERVICES Boot, *gBS = &Boot;
static jmp_buf Halt;
static EFI_STATUS StopStatus;
static jmp_buf CleanupHalt;
static BOOLEAN ExpectCleanupStop;
static void Pad2Message(CONST CHAR16 *Text) { (void)Text; }
static UINTN UnicodeSPrint(CHAR16 *Text, UINTN Bytes, CONST CHAR16 *Format, ...) {
 (void)Format;
 if (Bytes >= sizeof(*Text)) *Text = 0;
 return 0;
}
static void Pad2Stop(CONST CHAR16 *Text, EFI_STATUS Status) {
 (void)Text;
 StopStatus = Status;
 if (ExpectCleanupStop) longjmp(CleanupHalt, 1);
 longjmp(Halt, 1);
}

/* Only the guard case substitutes a policy that keeps asking for more I/O. */
static BOOLEAN Runaway;
static PAD2_PLUG_ACTION policyStep(PAD2_USB_PLUG *Policy, PAD2_PLUG_EVENT Event, uint64_t Now) {
 if (Runaway) return Pad2PlugReadVbus;
 return Pad2UsbPlugStep(Policy, Event, Now);
}
#define Pad2UsbPlugStep policyStep
#define PAD2_STOCK_UFS 1
static UINT64 ChCounter(void);
static UINT64 ChFrequency(void) { return 19200000; }
#include "Pad2UsbPowerSession.h"
#undef Pad2UsbPlugStep

enum Call {
 Find, Arm, Start, Status, Voltage, Subscribe, ReadRole, Control, Cid, Sink, Dual,
 Create, Periodic, Source, Limit, BoostOn, BoostOff, Scan, Cancel, CloseEvent,
 Quiesce, ChannelClose, FirmwareStop, OsRestore, CallbackOff, DeniedOff, EmergencyOff
};
static struct {
 UINT32 Known, Requested, Role;
 BOOLEAN Boost, External, TimerActive, WithdrawDuringLimit, Poisoned, StuckBoost, Closed;
 UINT32 BoostUv;
 UINT64 NowMs, VoltageDelayMs;
 EFI_STATUS CancelStatus, CloseStatus, QuiesceStatus;
 EFI_TPL Priority;
 EFI_EVENT_NOTIFY Notify;
 EFI_STATUS SourceStatus;
 enum Call FailRequest;
 UINTN Disks, Count, TplDenials;
 enum Call Log[128];
} hw;
static UINT64 ChCounter(void) { return hw.NowMs * (ChFrequency() / 1000); }

static void record(enum Call Call) {
 assert(hw.Count < sizeof(hw.Log) / sizeof(hw.Log[0]));
 hw.Log[hw.Count++] = Call;
}
static void expect(const enum Call *Calls, size_t Count, int Line) {
 if (hw.Count != Count || (Count && memcmp(hw.Log, Calls, Count * sizeof(*Calls)))) {
  fprintf(stderr, "Unexpected call trace at test line %d (%zu calls, expected %zu)\n",
          Line, (size_t)hw.Count, Count);
  assert(0);
 }
 hw.Count = 0;
}
#define EXPECT(...) do { const enum Call calls[] = {__VA_ARGS__}; \
 expect(calls, sizeof(calls) / sizeof(*calls), __LINE__); } while (0)

static EFI_STATUS Pad2UsbPowerFind(VOID) { record(Find); return EFI_SUCCESS; }
static EFI_STATUS Pad2UsbPowerProxyArm(VOID) { record(Arm); return EFI_SUCCESS; }
static VOID Pad2UsbPowerFirmwareStart(VOID) { record(Start); }
static EFI_STATUS Pad2UsbPowerProxyStatus(VOID) { record(Status); return EFI_SUCCESS; }
static EFI_STATUS Pad2UsbPowerChannelClose(VOID) { record(ChannelClose); return EFI_SUCCESS; }
static EFI_STATUS Pad2UsbPowerFirmwareStop(VOID) { record(FirmwareStop); return EFI_SUCCESS; }
static EFI_STATUS Pad2UsbPowerOsRestore(UINTN *Step) { record(OsRestore); *Step = 0; return EFI_SUCCESS; }
static EFI_STATUS Pad2UsbHostQuiesce(VOID) { record(Quiesce); return hw.QuiesceStatus; }
static VOID Pad2UsbPowerRequire(CONST CHAR16 *Check, EFI_STATUS S) {
 mPad2UsbPower.Check = Check;
 if (S != EFI_SUCCESS) Pad2Stop(Check, EFI_ERROR(S) ? S : EFI_DEVICE_ERROR);
}
static EFI_STATUS Pad2UsbPowerSource(UINT32 *Known, UINT32 *Requested) {
 assert(hw.Priority == TPL_CALLBACK || hw.Priority == TPL_APPLICATION);
 if (hw.Poisoned) return EFI_NOT_READY;
 record(Source);
 if (hw.SourceStatus != EFI_SUCCESS) {
  hw.Poisoned = TRUE; /* Failed poll in usb_power_source. */
  return hw.SourceStatus;
 }
 *Known = hw.Known;
 *Requested = hw.Requested;
 return EFI_SUCCESS;
}
static EFI_STATUS Pad2UsbPowerRequest(PAD2_UP_PROPERTY P, BOOLEAN Set, UINT32 Value, UINT32 *Result) {
 enum Call Call;
 UINT32 Reply = 0;
 BOOLEAN Off = P == Pad2UpBoost && Set == TRUE && Value == 0;
 /* The adapter authorizes writes. Only its off write has a callback exception. */
 if (hw.Priority != TPL_APPLICATION && !(hw.Priority == TPL_CALLBACK && Off)) {
  ++hw.TplDenials;
  return EFI_ACCESS_DENIED;
 }
 if (hw.Poisoned) {
  /* Gate emergency path: only an authorized off is transmitted, and it succeeds only
   * when VBUS reads low afterwards. Closed sessions refuse it. */
  if (!Off) return EFI_ACCESS_DENIED;
  if (hw.Closed) { record(DeniedOff); return EFI_ACCESS_DENIED; }
  record(EmergencyOff);
  if (!hw.StuckBoost) hw.Boost = FALSE;
  if (hw.Boost || hw.External) return EFI_DEVICE_ERROR;
  *Result = 0;
  return EFI_SUCCESS;
 }
 if (!Set) assert(Value == 0);
 switch (P) {
 case Pad2UpVoltage:
  assert(!Set);
  Call = Voltage;
  hw.NowMs += hw.VoltageDelayMs;
  Reply = hw.External ? 5000000 : hw.Boost ? hw.BoostUv : 0;
  break;
 case Pad2UpSubscribe: assert(!Set); Call = Subscribe; break;
 case Pad2UpCid: assert(!Set); Call = Cid; break;
 case Pad2UpTypeC:
  if (Set) {
   assert(Value <= 1);
   hw.Role = Value;
   Call = Value ? Sink : Dual;
  } else {
   Reply = hw.Role;
   Call = ReadRole;
  }
  break;
 case Pad2UpApControl: assert(Set && Value == 1); Call = Control; break;
 case Pad2UpCurrent: assert(Set && Value == 500);
  Call = Limit;
  if (hw.WithdrawDuringLimit) hw.Requested = 0;
  break;
 case Pad2UpBoost:
  assert(Set && Value <= 1);
  Call = Value ? BoostOn : BoostOff;
  if (Off && hw.Priority == TPL_CALLBACK) Call = CallbackOff;
  /* Model delivery even when the boost-on acknowledgement fails. */
  hw.Boost = (BOOLEAN)Value;
  break;
 default: assert(0); return EFI_UNSUPPORTED;
 }
 record(Call);
 if (Call == hw.FailRequest) {
  hw.Poisoned = TRUE;
  return EFI_DEVICE_ERROR;
 }
 *Result = Reply;
 return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI create(UINT32 Type, EFI_TPL Tpl, EFI_EVENT_NOTIFY Notify,
                                VOID *Context, EFI_EVENT *Event) {
 assert(Type == (EVT_TIMER | EVT_NOTIFY_SIGNAL) && Tpl == TPL_CALLBACK);
 assert(Notify == Pad2UsbPlugWatch && !Context && !hw.Notify);
 hw.Notify = Notify;
 *Event = &hw;
 record(Create);
 return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI timer(EFI_EVENT Event, EFI_TIMER_DELAY Type, UINT64 Time) {
 assert(Event == &hw);
 if (Type == TimerPeriodic) {
  assert(!hw.TimerActive && Time == 1000000);
  hw.TimerActive = TRUE;
  record(Periodic);
 } else {
  assert(Type == TimerCancel && !Time && hw.TimerActive && !mPad2UsbPlug.Ended);
  record(Cancel);
  if (hw.CancelStatus != EFI_SUCCESS) return hw.CancelStatus;
  hw.TimerActive = FALSE;
 }
 return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI closeEvent(EFI_EVENT Event) {
 assert(Event == &hw && !hw.TimerActive && mPad2UsbPlug.Ended);
 record(CloseEvent);
 return hw.CloseStatus;
}
static EFI_STATUS EFIAPI stall(UINTN Time) { assert(Time == 500000); return EFI_SUCCESS; }
static EFI_TPL EFIAPI raiseTpl(EFI_TPL Tpl) {
 EFI_TPL Old = hw.Priority;
 assert(Old == TPL_APPLICATION && Tpl == TPL_CALLBACK);
 hw.Priority = Tpl;
 return Old;
}
static VOID EFIAPI restoreTpl(EFI_TPL Old) {
 assert(hw.Priority == TPL_CALLBACK && Old == TPL_APPLICATION);
 hw.Priority = Old;
}

static void reset(void) {
 memset(&hw, 0, sizeof(hw));
 memset(&mPad2UsbPower, 0, sizeof(mPad2UsbPower));
 mPad2UsbPlug = (PAD2_USB_PLUG){0};
 mPad2UsbPlugLastMs = 0;
 mPad2UsbPlugArmed = mPad2UsbPlugChild = mPad2UsbPlugTimerCut = FALSE;
 hw.BoostUv = 5000000;
 mPad2UsbPlugRescan = mPad2UsbExternalPower = Runaway = FALSE;
 hw.Known = hw.Role = 1;
 hw.Priority = TPL_APPLICATION;
}
static void beginAt(UINT64 FirstServiceMs) {
 assert(Pad2UsbPowerBegin());
 EXPECT(Find, Arm, Start, Status, Voltage, Subscribe, ReadRole, Control,
        ReadRole, Cid, Sink, Dual, ReadRole, Create, Periodic);
 assert(mPad2UsbPower.Started && hw.TimerActive && !mPad2UsbExternalPower);
 assert(mPad2UsbPlug.Phase == Pad2PlugSearching);
 /* Until the host stack is up (Pad2UsbHost.h sets the flag) the monitor stays silent. */
 assert(!mPad2UsbPlugArmed);
 Pad2UsbPlugService(100);
 assert(hw.Count == 0 && !mPad2UsbPlugRescan && mPad2UsbPlugLastMs == 0);
 mPad2UsbPlugArmed = TRUE;
 hw.NowMs = FirstServiceMs;
 Pad2UsbPlugService(hw.NowMs);
 assert(hw.Count == 0 && !mPad2UsbPlugRescan);
}
static void begin(void) { beginAt(100); }
static void watch(void) {
 assert(hw.TimerActive && hw.Priority == TPL_APPLICATION);
 hw.Priority = TPL_CALLBACK;
 hw.Notify(&hw, NULL);
 hw.Priority = TPL_APPLICATION;
}
static void advance(UINT64 ElapsedMs) {
 hw.NowMs += ElapsedMs;
 assert(hw.Priority == TPL_APPLICATION);
 Pad2UsbPlugService(hw.NowMs);
 if (mPad2UsbPlugRescan) {
  record(Scan);
  Pad2UsbPlugScanned(hw.Disks, hw.NowMs);
  assert(!mPad2UsbPlugRescan && hw.Priority == TPL_APPLICATION);
 }
}
static void tick(void) { advance(100); }
static void state(BOOLEAN Powered, EFI_STATUS Error, int Busy, UINT32 Disks) {
 assert(hw.Boost == Powered && mPad2UsbPower.Powered == Powered);
 assert(mPad2UsbPower.WatchError == Error);
 assert(Pad2UsbPlugBusy(&mPad2UsbPlug) == Busy && Pad2UsbPlugDisks(&mPad2UsbPlug) == Disks);
}
static void empty(void) {
 begin();
 state(FALSE, EFI_SUCCESS, 1, 0);
 for (unsigned i = 0; i < 14; ++i) { tick(); EXPECT(Source); }
 tick();
 EXPECT(Source, Scan);
 state(FALSE, EFI_SUCCESS, 0, 0);
}
static void lateFirstService(void) {
 beginAt(20000);
 advance(1399);
 EXPECT(Source);
 advance(100);
 EXPECT(Source);
 state(FALSE, EFI_SUCCESS, 1, 0);
 advance(100);
 EXPECT(Source, Scan);
 state(FALSE, EFI_SUCCESS, 0, 0);
}
static void powerTick(void) {
 tick();
 EXPECT(Source, Voltage, Limit, Source, BoostOn, Voltage, Voltage);
 state(TRUE, EFI_SUCCESS, 1, 0);
}
static void attached(void) {
 hw.Requested = hw.Disks = 1;
 begin();
 powerTick();
 for (unsigned i = 0; i < 14; ++i) {
  tick();
  EXPECT(Source, Voltage);
 }
 tick();
 EXPECT(Source, Scan);
 state(TRUE, EFI_SUCCESS, 0, 1);
}
static void replug(void) {
 attached();
 hw.Requested = hw.Disks = 0;
 tick();
 EXPECT(Source, BoostOff, Scan);
 state(FALSE, EFI_SUCCESS, 0, 0);
 hw.Requested = hw.Disks = 1;
 for (unsigned i = 0; i < 4; ++i) {
  tick();
  EXPECT(Source);
  state(FALSE, EFI_SUCCESS, 0, 0);
 }
 powerTick();
}
static void externalBegin(void) {
 hw.External = TRUE;
 assert(!Pad2UsbPowerBegin());
 EXPECT(Find, Arm, Start, Status, Voltage, ChannelClose, FirmwareStop, OsRestore);
 assert(mPad2UsbExternalPower && !mPad2UsbPower.Started && !hw.Notify);
 state(FALSE, EFI_SUCCESS, 0, 0);
}
static void externalLater(void) {
 empty();
 hw.External = TRUE;
 hw.Requested = 1;
 for (unsigned i = 0; i < 16; ++i) {
  tick();
  EXPECT(Source, Voltage);
  state(FALSE, EFI_SUCCESS, 0, 0);
 }
}
static void failedBoost(void) {
 hw.Requested = 1;
 begin();
 hw.FailRequest = BoostOn;
 tick();
 /* The policy off goes through the gate's emergency path and is confirmed by VBUS,
  * so the menu reports "Removable disks stopped", not the unplug warning. */
 EXPECT(Source, Voltage, Limit, Source, BoostOn, EmergencyOff);
 assert(hw.Poisoned);
 state(FALSE, EFI_DEVICE_ERROR, 0, 0);
}
static void failedBoostStuck(void) {
 hw.Requested = 1;
 begin();
 hw.FailRequest = BoostOn;
 hw.StuckBoost = TRUE;
 tick();
 /* VBUS stays high: the policy off and SafeOff are both sent, neither confirms.
  * On its next pass the menu stops with "could not be confirmed off". */
 EXPECT(Source, Voltage, Limit, Source, BoostOn, EmergencyOff, EmergencyOff);
 state(TRUE, EFI_DEVICE_ERROR, 0, 0);
}
static void failedRead(void) {
 attached();
 hw.FailRequest = Voltage;
 tick();
 EXPECT(Source, Voltage, EmergencyOff);
 state(FALSE, EFI_DEVICE_ERROR, 0, 1);
}
static void failedSource(void) {
 attached();
 hw.SourceStatus = EFI_TIMEOUT;
 tick();
 EXPECT(Source, EmergencyOff);
 state(FALSE, EFI_TIMEOUT, 0, 1);
}
static void failedSourceClosed(void) {
 attached();
 hw.SourceStatus = EFI_TIMEOUT;
 hw.Closed = TRUE;
 tick();
 EXPECT(Source, DeniedOff);
 state(TRUE, EFI_TIMEOUT, 0, 1);
}
static void withdrawDuringLimit(void) {
 hw.Requested = hw.WithdrawDuringLimit = TRUE;
 begin();
 tick();
 EXPECT(Source, Voltage, Limit, Source);
 state(FALSE, EFI_SUCCESS, 0, 0);
}
static void childWithdrawal(void) {
 attached();
 hw.Requested = hw.Disks = 0;
 watch();
 assert(hw.Count == 0 && !mPad2UsbPlugTimerCut && hw.Boost);
 mPad2UsbPlugChild = TRUE;
 hw.Known = 0;
 watch();
 EXPECT(Source);
 assert(hw.Boost && !mPad2UsbPlugTimerCut);
 hw.Known = 1;
 watch();
 EXPECT(Source, CallbackOff);
 assert(mPad2UsbPlugTimerCut && !mPad2UsbPower.Powered && !hw.Boost);
 watch();
 assert(hw.Count == 0);
 mPad2UsbPlugChild = FALSE;
 /* The cut is replayed as an ordinary withdrawal: the policy's repeat off is answered
  * locally (power already confirmed off), then the removal scan, keeping the attempt
  * count and starting the removal debounce. */
 unsigned Attempts = mPad2UsbPlug.Attempts;
 tick();
 EXPECT(Source, Scan);
 assert(!mPad2UsbPlugTimerCut && mPad2UsbPlug.Attempts == Attempts && mPad2UsbPlug.Debounce);
 state(FALSE, EFI_SUCCESS, 0, 0);
}
static void verifyDeadline(void) {
 hw.Requested = 1;
 hw.BoostUv = 0;
 begin();
 tick();
 EXPECT(Source, Voltage, Limit, Source, BoostOn, Voltage, Voltage);
 assert(mPad2UsbPlug.Phase == Pad2PlugVerifying);
 advance(30);
 advance(69);
 assert(hw.Count == 0);
 advance(1);
 EXPECT(Source, Voltage);
 hw.BoostUv = 5000000; /* A valid reading now would be too late. */
 advance(1500);
 EXPECT(Source, BoostOff);
 state(FALSE, EFI_DEVICE_ERROR, 0, 0);
}
static void lateVoltageReply(void) {
 hw.Requested = 1;
 hw.BoostUv = 0;
 begin();
 tick();
 EXPECT(Source, Voltage, Limit, Source, BoostOn, Voltage, Voltage);
 assert(mPad2UsbPlug.Phase == Pad2PlugVerifying && mPad2UsbPlug.Since == hw.NowMs);
 hw.BoostUv = 5000000;
 hw.VoltageDelayMs = 2;
 advance(999);
 EXPECT(Source, Voltage, BoostOff);
 assert(mPad2UsbPlug.Phase == Pad2PlugFailed);
 state(FALSE, EFI_DEVICE_ERROR, 0, 0);
}
static void cleanupFailure(enum Call Failure) {
 attached();
 if (Failure == Cancel) hw.CancelStatus = EFI_TIMEOUT;
 else if (Failure == CloseEvent) hw.CloseStatus = EFI_ACCESS_DENIED;
 else hw.QuiesceStatus = EFI_DEVICE_ERROR;
 ExpectCleanupStop = TRUE;
 if (setjmp(CleanupHalt) == 0) {
  Pad2UsbPowerCleanup(NULL);
  assert(0 && "cleanup failure must stop");
 }
 ExpectCleanupStop = FALSE;
 if (Failure == Cancel) {
  EXPECT(Cancel, BoostOff);
  assert(StopStatus == EFI_TIMEOUT && hw.TimerActive);
 } else if (Failure == CloseEvent) {
  EXPECT(Cancel, CloseEvent, BoostOff);
  assert(StopStatus == EFI_ACCESS_DENIED && !hw.TimerActive && mPad2UsbPlug.Ended);
 } else {
  EXPECT(Cancel, CloseEvent, Quiesce, BoostOff);
  assert(StopStatus == EFI_DEVICE_ERROR && !hw.TimerActive);
 }
 assert(!mPad2UsbPlugArmed && !hw.Boost && !mPad2UsbPower.Powered);
}
static void failedCancel(void) { cleanupFailure(Cancel); }
static void failedClose(void) { cleanupFailure(CloseEvent); }
static void failedQuiesce(void) { cleanupFailure(Quiesce); }
static void cleanup(void) {
 attached();
 assert(Pad2UsbPowerCleanup(NULL) == EFI_SUCCESS);
 EXPECT(Cancel, CloseEvent, Quiesce, BoostOff, ReadRole, Cid, Sink, Dual,
        ReadRole, ChannelClose, FirmwareStop, OsRestore);
 assert(!mPad2UsbPower.Started && !mPad2UsbPower.Watch && mPad2UsbPlug.Ended);
 hw.Priority = TPL_CALLBACK;
 hw.Notify(&hw, NULL);
 hw.Priority = TPL_APPLICATION;
 assert(hw.Count == 0 && !mPad2UsbPlugRescan);
 state(FALSE, EFI_SUCCESS, 0, 0);
}
static void guard(void) {
 begin();
 Runaway = TRUE;
 Pad2UsbPlugRun((PAD2_PLUG_EVENT){.Kind = Pad2PlugTick}, hw.NowMs);
 EXPECT(Voltage, Voltage, Voltage, Voltage, Voltage, Voltage, Voltage, Voltage);
 state(FALSE, EFI_DEVICE_ERROR, 1, 0);
}
/* The service call itself consumes wall time. Test from completion of the
 * verifying read, including a later sample whose completion crosses +1500. */
static void delayedSettle(void) {
 beginAt(20000);
 hw.VoltageDelayMs = 50;
 hw.Requested = hw.Disks = 1;
 powerTick();
 assert(mPad2UsbPlug.Phase == Pad2PlugSettling && mPad2UsbPlug.Since == 20200);
 assert(hw.NowMs == 20250);
 advance(1449);
 EXPECT(Source, Voltage);
 assert(mPad2UsbPlug.Phase == Pad2PlugSettling && hw.NowMs == 21749);
 advance(50);
 EXPECT(Source, Scan);
 state(TRUE, EFI_SUCCESS, 0, 1);
}

static void delayedVerify(unsigned ReplyMs) {
 beginAt(20000);
 hw.VoltageDelayMs = 50;
 hw.Requested = 1;
 hw.BoostUv = 0;
 powerTick();
 assert(mPad2UsbPlug.Phase == Pad2PlugVerifying && mPad2UsbPlug.Since == 20150);
 assert(hw.NowMs == 20250);
 hw.BoostUv = 5000000;
 advance(ReplyMs - 150);
 assert(hw.NowMs == 20150 + ReplyMs);
 if (ReplyMs == 1000) {
  EXPECT(Source, Voltage);
  assert(mPad2UsbPlug.Phase == Pad2PlugSettling && mPad2UsbPlug.Since == hw.NowMs);
 } else {
  EXPECT(Source, Voltage, BoostOff);
  state(FALSE, EFI_DEVICE_ERROR, 0, 0);
 }
}
static void delayedVerifyAtDeadline(void) { delayedVerify(1000); }
static void delayedVerifyPastDeadline(void) { delayedVerify(1001); }

static void cutDuringChild(void) {
 attached();
 mPad2UsbPlugChild = TRUE;
 hw.Requested = hw.Disks = 0;
 watch();
 EXPECT(Source, CallbackOff);
 assert(mPad2UsbPlugTimerCut && !mPad2UsbPower.Powered && !hw.Boost);
 mPad2UsbPlugChild = FALSE;
}

static void childAlreadyReplugged(void) {
 cutDuringChild();
 hw.Requested = 1;
 advance(100);
 EXPECT(Source, Scan); /* the replayed off is answered locally */
 assert(mPad2UsbPlug.Attempts == 1 && mPad2UsbPlug.RemovedAt == hw.NowMs);
 advance(400);
 EXPECT(Source);
 advance(99);
 assert(hw.Count == 0 && !hw.Boost);
 advance(1);
 EXPECT(Source, Voltage, Limit, Source, BoostOn, Voltage, Voltage);
 assert(hw.Boost && mPad2UsbPlug.Attempts == 2);
}

static void faultAfterRemovalRequest(void) {
 cutDuringChild();
 hw.SourceStatus = EFI_TIMEOUT;
 hw.NowMs += 100;
 Pad2UsbPlugService(hw.NowMs);
 EXPECT(Source);
 /* Both flags are set; the menu checks WatchError before it serves the scan. */
 assert(mPad2UsbPower.WatchError == EFI_TIMEOUT && mPad2UsbPlugRescan);
 assert(!mPad2UsbPower.Powered && !hw.Boost);
}

/* The production conversion must stay monotonic where ticks*1000 used to wrap. */
static void conversionWrapDuringSettle(void) {
 const UINT64 F = 19200000, T = UINT64_MAX / 1000 - 5;
 UINT64 A = Pad2UsbPlugCounterMs(T, F), B = Pad2UsbPlugCounterMs(T + F / 10, F);
 assert(B >= A && B - A >= 99 && B - A <= 101);
 assert(Pad2UsbPlugCounterMs(UINT64_MAX, F) > A && Pad2UsbPlugCounterMs(F, F) == 1000);
 assert(Pad2UsbPlugCounterMs(123, 0) == 0);
}

static void failedReplayAfterCut(void) {
 cutDuringChild();
 /* The replay sends no write, so a transport that would fail an off is never used. */
 hw.FailRequest = BoostOff;
 tick();
 assert(!hw.Poisoned && !hw.Boost && mPad2UsbPlug.Phase != Pad2PlugFailed);
 assert(mPad2UsbPower.WatchError == EFI_SUCCESS && !mPad2UsbPower.Powered);
 EXPECT(Source, Scan);
}

int main(void) {
 static void (*const cases[])(void) = {empty, lateFirstService, attached, replug, externalBegin, externalLater,
                                       failedBoost, failedBoostStuck, failedRead, failedSource, failedSourceClosed, withdrawDuringLimit, childWithdrawal,
                                       verifyDeadline, lateVoltageReply, cleanup, failedCancel, failedClose,
                                       failedQuiesce, guard, delayedSettle, delayedVerifyAtDeadline,
                                       delayedVerifyPastDeadline, childAlreadyReplugged, faultAfterRemovalRequest,
                                       conversionWrapDuringSettle, failedReplayAfterCut};
 Boot.CreateEvent = create;
 Boot.SetTimer = timer;
 Boot.CloseEvent = closeEvent;
 Boot.Stall = stall;
 Boot.RaiseTPL = raiseTpl;
 Boot.RestoreTPL = restoreTpl;
 if (setjmp(Halt)) {
  fprintf(stderr, "Unexpected firmware stop (0x%llx)\n", (unsigned long long)StopStatus);
  return 1;
 }
 size_t count = sizeof(cases) / sizeof(cases[0]);
 for (size_t i = 0; i < count; ++i) {
  reset();
  cases[i]();
  assert(hw.TplDenials == 0 && "request denied at caller TPL");
 }
 printf("PASS: %zu hot-plug session cases\n", count);
 return 0;
}

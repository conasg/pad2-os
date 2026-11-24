#ifndef PAD2_USB_PLUG_H
#define PAD2_USB_PLUG_H
/*
 * Zero-init one instance per menu visit. Begin starts a 1500 ms search.
 * An attach during initial settle takes the power path immediately; an attach
 * during a scan waits for ScanDone. Check low VBUS, set the current limit,
 * and recheck the latest grant. Losing a grant invalidates both checks.
 * Count attempts at BoostOn. Delivery may be ambiguous even on failure.
 *
 * Verify boosted VBUS within 1000 ms, then settle 1500 ms before scanning.
 * Tick every 100 ms, including after enumeration. Withdrawal stops power and
 * rescans. Ignore grants for 500 ms from confirmed removal. Disk counts are
 * committed only by completed scans. Times are monotonic milliseconds.
 *
 * The adapter serializes events and completes each I/O action once. Safety
 * shutdown (withdrawal, verify timeout, protocol fault or End) supersedes
 * pending work: retire its callback and order BoostOff after any issued write.
 * Never deliver a retired callback as a completion of the new action.
 * Fault is latched before returning a safety BoostOff; query status even if
 * no Fault action was returned. An outstanding/failed stop is not duplicated
 * on fault entry. End retries an unconfirmed failed stop, or leaves a pending
 * stop in place. After End the instance is inert, including late callbacks.
 */
#include <stdint.h>

typedef enum {
 Pad2PlugOff, Pad2PlugSearching, Pad2PlugWatching, Pad2PlugChecking,
 Pad2PlugLimiting, Pad2PlugStarting, Pad2PlugVerifying, Pad2PlugSettling,
 Pad2PlugScanning, Pad2PlugOnline, Pad2PlugStopping, Pad2PlugFailed
} PAD2_PLUG_PHASE;
typedef enum {
 Pad2PlugTick, Pad2PlugSourceUpdate, Pad2PlugVbusRead, Pad2PlugBoostDone,
 Pad2PlugLimitDone, Pad2PlugScanDone, Pad2PlugBegin, Pad2PlugEnd
} PAD2_PLUG_KIND;
typedef struct {
 PAD2_PLUG_KIND Kind;
 unsigned Known,Requested,Ok;
 uint32_t Microvolts,Disks;
} PAD2_PLUG_EVENT;
typedef enum {
 Pad2PlugNone, Pad2PlugReadVbus, Pad2PlugSetLimit500mA, Pad2PlugBoostOn,
 Pad2PlugBoostOff, Pad2PlugRescan, Pad2PlugFault
} PAD2_PLUG_ACTION;
typedef struct PAD2_USB_PLUG {
 PAD2_PLUG_PHASE Phase;
 PAD2_PLUG_ACTION Pending;
 uint64_t Since,RemovedAt;
 uint32_t Disks;
 unsigned Granted,Invalidated,MightBeOn,Debounce,Attempts,LowReads,Ended;
} PAD2_USB_PLUG;

static inline int Pad2UsbPlugBusy(const PAD2_USB_PLUG *s) {
 return s->Phase!=Pad2PlugOff && s->Phase!=Pad2PlugWatching &&
        s->Phase!=Pad2PlugOnline && s->Phase!=Pad2PlugFailed;
}
static inline uint32_t Pad2UsbPlugDisks(const PAD2_USB_PLUG *s) {
 return s->Disks;
}
static inline const char *Pad2UsbPlugStatus(const PAD2_USB_PLUG *s) {
 switch(s->Phase){
 case Pad2PlugFailed: return "Fault";
 case Pad2PlugSearching: case Pad2PlugSettling: case Pad2PlugScanning: return "Scanning";
 case Pad2PlugOnline: case Pad2PlugWatching: return s->Disks?"Ready":"Watching";
 case Pad2PlugOff: return "Watching";
 default: return "Powering";
 }
}
static inline PAD2_PLUG_ACTION Pad2PlugIssue(PAD2_USB_PLUG *s,PAD2_PLUG_PHASE phase,
                                            PAD2_PLUG_ACTION action) {
 s->Phase=phase;
 return s->Pending=action;
}
static inline PAD2_PLUG_ACTION Pad2PlugFail(PAD2_USB_PLUG *s) {
 s->Phase=Pad2PlugFailed;
 if(s->Pending==Pad2PlugBoostOff)return Pad2PlugNone;
 if(s->MightBeOn)return s->Pending=Pad2PlugBoostOff;
 s->Pending=Pad2PlugNone;
 return Pad2PlugFault;
}
static inline PAD2_PLUG_ACTION Pad2PlugCheck(PAD2_USB_PLUG *s) {
 s->Invalidated=0;
 if(!s->Granted)return Pad2PlugIssue(s,Pad2PlugWatching,Pad2PlugNone);
 if(s->Attempts>=5)return Pad2PlugFail(s);
 return Pad2PlugIssue(s,Pad2PlugChecking,Pad2PlugReadVbus);
}
static inline PAD2_PLUG_ACTION Pad2UsbPlugStep(PAD2_USB_PLUG *s,PAD2_PLUG_EVENT e,uint64_t now) {
 if(s->Ended)return Pad2PlugNone;
 if(e.Kind==Pad2PlugEnd){
  int stop=s->MightBeOn && s->Pending!=Pad2PlugBoostOff;
  *s=(PAD2_USB_PLUG){.Ended=1};
  return stop?Pad2PlugBoostOff:Pad2PlugNone;
 }
 if(s->Phase==Pad2PlugFailed){
  if(s->Pending==Pad2PlugBoostOff && e.Kind==Pad2PlugBoostDone){
   s->Pending=Pad2PlugNone;
   if(e.Ok)s->MightBeOn=0;
  }
  return Pad2PlugNone;
 }
 if(e.Kind==Pad2PlugBegin){
  if(s->Phase==Pad2PlugOff){s->Phase=Pad2PlugSearching;s->Since=now;}
  return Pad2PlugNone;
 }
 if(s->Phase==Pad2PlugVerifying){
  uint64_t elapsed=now-s->Since;
  if(elapsed>1000 || (elapsed==1000 && !(e.Kind==Pad2PlugVbusRead && e.Ok &&
     e.Microvolts>=4400000 && e.Microvolts<=5500000)))return Pad2PlugFail(s);
 }
 if(e.Kind==Pad2PlugSourceUpdate){
  if(s->Phase==Pad2PlugOff || s->Phase==Pad2PlugStopping)return Pad2PlugNone;
  if(s->Debounce && now-s->RemovedAt>=500)s->Debounce=0;
  s->Granted=e.Known && e.Requested && !s->Debounce;
  if(!s->Granted)s->Invalidated=1;
  if(s->MightBeOn && e.Known && !e.Requested)
   return Pad2PlugIssue(s,Pad2PlugStopping,Pad2PlugBoostOff);
  if(s->Granted && (s->Phase==Pad2PlugSearching || s->Phase==Pad2PlugWatching))
   return Pad2PlugCheck(s);
  return Pad2PlugNone;
 }
 if(e.Kind==Pad2PlugTick){
  if(s->Pending!=Pad2PlugNone)return Pad2PlugNone;
  if((s->Phase==Pad2PlugSearching || s->Phase==Pad2PlugSettling) && now-s->Since>=1500)
   return Pad2PlugIssue(s,Pad2PlugScanning,Pad2PlugRescan);
  if(s->Phase==Pad2PlugVerifying || s->Phase==Pad2PlugSettling || s->Phase==Pad2PlugOnline)
   return s->Pending=Pad2PlugReadVbus;
  return Pad2PlugNone;
 }

 PAD2_PLUG_ACTION done=s->Pending;
 switch(done){
 case Pad2PlugReadVbus: if(e.Kind!=Pad2PlugVbusRead)return Pad2PlugFail(s); break;
 case Pad2PlugSetLimit500mA: if(e.Kind!=Pad2PlugLimitDone)return Pad2PlugFail(s); break;
 case Pad2PlugBoostOn: case Pad2PlugBoostOff:
  if(e.Kind!=Pad2PlugBoostDone)return Pad2PlugFail(s);
  break;
 case Pad2PlugRescan: if(e.Kind!=Pad2PlugScanDone)return Pad2PlugFail(s); break;
 default: return Pad2PlugFail(s);
 }
 s->Pending=Pad2PlugNone;
 if(!e.Ok){
  if(done==Pad2PlugBoostOff){s->Phase=Pad2PlugFailed;return Pad2PlugFault;}
  return Pad2PlugFail(s);
 }
 switch(done){
 case Pad2PlugReadVbus:
  if(s->Phase==Pad2PlugChecking){
   if(e.Microvolts>800000)s->Granted=0;
   if(!s->Granted || s->Invalidated)return Pad2PlugCheck(s);
   return Pad2PlugIssue(s,Pad2PlugLimiting,Pad2PlugSetLimit500mA);
  }
  if(e.Microvolts>5500000)return Pad2PlugFail(s);
  if(s->Phase==Pad2PlugVerifying){
   if(e.Microvolts>=4400000){s->Phase=Pad2PlugSettling;s->Since=now;}
  }else if(e.Microvolts>=4400000)s->LowReads=0;
  else if(++s->LowReads>2)return Pad2PlugFail(s);
  break;
 case Pad2PlugSetLimit500mA:
  if(!s->Granted || s->Invalidated)return Pad2PlugCheck(s);
  s->Attempts++;
  s->MightBeOn=1;
  return Pad2PlugIssue(s,Pad2PlugStarting,Pad2PlugBoostOn);
 case Pad2PlugBoostOn:
  s->Since=now;
  s->LowReads=0;
  return Pad2PlugIssue(s,Pad2PlugVerifying,Pad2PlugReadVbus);
 case Pad2PlugBoostOff:
  s->MightBeOn=s->Granted=0;
  s->Debounce=1;
  s->RemovedAt=now;
  return Pad2PlugIssue(s,Pad2PlugScanning,Pad2PlugRescan);
 case Pad2PlugRescan:
  s->Disks=e.Disks;
  if(!s->MightBeOn)return Pad2PlugCheck(s);
  s->Phase=Pad2PlugOnline;
  break;
 default: break;
 }
 return Pad2PlugNone;
}
#endif

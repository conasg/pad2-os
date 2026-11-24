/* Private RAM-only timing format. All integer fields are little-endian on ARM64.
 * Consumers must validate version, size, count, frequency and counter ordering.
 */
#ifndef PAD2_BOOT_PROFILE_H
#define PAD2_BOOT_PROFILE_H

#define PAD2_PROFILE_SIGNATURE 0x31464F5250324450ULL /* PD2PROF1 */
#define PAD2_PROFILE_CAPACITY 256U
#define PAD2_PROFILE_NONE 0xFFFFFFFFU
#define PAD2_PROFILE_GUID {0xc57e6b2f,0x2d67,0x4d23,{0xb5,0x9a,0x18,0xab,0x32,0x5c,0xdc,0xe7}}
#define PAD2_PROFILE_HOB_GUID {0x8469bdc5,0x4cb9,0x4f49,{0xab,0x0c,0xdd,0x26,0xc8,0x2d,0x17,0xd2}}

typedef struct {
  EFI_GUID Guid;
  UINT32 Phase;             /* 0x40 load, 0x42 start, 0x44 firmware volume */
  UINT32 Closed;            /* 0 means still executing at the snapshot */
  UINT64 Begin;
  UINT64 End;
  UINT64 TraceBefore;
  UINT64 TraceAfter;
  UINT64 Status;
} PAD2_PROFILE_RECORD;

typedef struct {
  UINT64 Signature;
  UINT32 Version;
  UINT32 Capacity;
  UINT32 Count;
  UINT32 Dropped;
  UINT64 Frequency;
  UINT64 FirstDispatch;
  UINT64 MenuEntry;
  UINT64 MenuVisible;
  UINT64 MenuReady;
  UINT64 ShimEntry;
  UINT64 SecEntry;
  UINT64 TraceTicks;
  UINT64 TraceCalls;
  UINT64 InvalidPairs;
  PAD2_PROFILE_RECORD Records[PAD2_PROFILE_CAPACITY];
} PAD2_BOOT_PROFILE;

#ifndef PAD2_PROFILE_HOST
STATIC inline UINT64 Pad2ProfileCounter(VOID) {
  UINT64 Ticks;
  __asm__ volatile("isb\n mrs %0, cntvct_el0" : "=r"(Ticks) :: "memory");
  return Ticks;
}
STATIC inline UINT64 Pad2ProfileFrequency(VOID) {
  UINT64 Frequency;
  __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(Frequency));
  return Frequency;
}
#endif

/* Fixed-capacity append; failure is observable and never overwrites a record. */
STATIC inline UINT32 Pad2ProfileBegin(PAD2_BOOT_PROFILE *Profile, UINT32 Phase,
                                      CONST EFI_GUID *Guid, UINT64 Begin,
                                      UINT64 TraceBefore) {
  PAD2_PROFILE_RECORD *Record;
  UINT32 Index;
  if (Profile->Count >= PAD2_PROFILE_CAPACITY) {
    ++Profile->Dropped;
    return PAD2_PROFILE_NONE;
  }
  Index = Profile->Count++;
  Record = &Profile->Records[Index];
  Record->Guid = *Guid;
  Record->Phase = Phase;
  Record->Closed = 0;
  Record->Begin = Begin;
  Record->End = 0;
  Record->TraceBefore = TraceBefore;
  Record->TraceAfter = 0;
  Record->Status = 0;
  return Index;
}

STATIC inline VOID Pad2ProfileFinish(PAD2_BOOT_PROFILE *Profile, UINT32 Index,
                                     UINT64 End, UINT64 TraceAfter, UINT64 Status) {
  PAD2_PROFILE_RECORD *Record;
  if (Index == PAD2_PROFILE_NONE) return;
  if (Index >= Profile->Count || Index >= PAD2_PROFILE_CAPACITY) {
    ++Profile->InvalidPairs;
    return;
  }
  Record = &Profile->Records[Index];
  if (Record->Closed || End < Record->Begin) {
    ++Profile->InvalidPairs;
    return;
  }
  Record->End = End;
  Record->TraceAfter = TraceAfter;
  Record->Status = Status;
  Record->Closed = 1;
}
#endif

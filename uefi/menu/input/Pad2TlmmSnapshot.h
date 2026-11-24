/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Snapshot collection only: no MMIO, protocol calls, ownership claim or writes.
 * The platform reader must first qualify pin-bank mapping, power, access and
 * read semantics. Generation tracks that qualified resource/ownership session;
 * equal generation values alone are not a lock against concurrent owners.
 * Two matching observations cannot exclude an intervening change or prove
 * that six pins were observed atomically. Backend serialization is required.
 */
#ifndef PAD2_TLMM_SNAPSHOT_H
#define PAD2_TLMM_SNAPSHOT_H
#include <stdint.h>
#include <stddef.h>
#define PAD2_TLMM_TOUCH_PINS 6u

typedef enum {
 Pad2TlmmSnapshotOk=0, Pad2TlmmSnapshotInvalid, Pad2TlmmSnapshotNotReady,
 Pad2TlmmSnapshotReadFailed, Pad2TlmmSnapshotGenerationChanged,
 Pad2TlmmSnapshotUnstable
} PAD2_TLMM_SNAPSHOT_RESULT;
typedef struct {
 uint32_t Pin,Control,IoFirst,IoLast;
} PAD2_TLMM_PIN_SNAPSHOT;
typedef struct {
 uint64_t Generation;
 PAD2_TLMM_PIN_SNAPSHOT Pins[PAD2_TLMM_TOUCH_PINS];
 unsigned Valid;
} PAD2_TLMM_SNAPSHOT;
typedef struct {
 unsigned Pass; /* 0=initial generation; 1/2=read pass; 3=final validation */
 uint32_t Pin; /* UINT32_MAX when not attributed to a pin */
 uint64_t ReaderStatus; /* opaque: only zero is accepted as success */
} PAD2_TLMM_SNAPSHOT_DIAG;
typedef uint64_t (*PAD2_TLMM_READ_PIN)(void *,uint32_t,uint32_t *,uint32_t *);
typedef uint64_t (*PAD2_TLMM_READ_GENERATION)(void *,uint64_t *);
typedef struct {
 void *Context;
 PAD2_TLMM_READ_PIN ReadPin;
 PAD2_TLMM_READ_GENERATION ReadGeneration;
} PAD2_TLMM_SNAPSHOT_READER;
typedef struct {
 unsigned Mux,Pull,DriveCode,OutputEnabled,EgpioPresent,EgpioEnabled;
 unsigned InputLevel,OutputLatch;
} PAD2_TLMM_FIELDS;

static inline uint32_t Pad2TlmmTouchPin(unsigned index){
 switch(index){case 0:return 48;case 1:return 49;case 2:return 50;
 case 3:return 51;case 4:return 161;case 5:return 162;default:return UINT32_MAX;}
}
static inline PAD2_TLMM_FIELDS Pad2TlmmDecode(uint32_t control,uint32_t io){
 PAD2_TLMM_FIELDS f;
 f.Mux=(control>>2)&15u;f.Pull=control&3u;f.DriveCode=(control>>6)&7u;
 f.OutputEnabled=(control>>9)&1u;f.EgpioPresent=(control>>11)&1u;
 f.EgpioEnabled=(control>>12)&1u;f.InputLevel=io&1u;f.OutputLatch=(io>>1)&1u;
 return f;
}
/* Bounded twelve pair-reads, three generation checks, no retries. Raw control
 * and all IO bits except live input must agree across passes. Invalid/partial
 * state is never published as usable snapshot data. Reset/IRQ pins are included
 * for observation; collecting them grants no right to change them.
 * out/diag must not overlap each other or the reader/context's storage.
 */
static inline PAD2_TLMM_SNAPSHOT_RESULT Pad2TlmmCapture(
 const PAD2_TLMM_SNAPSHOT_READER *r,PAD2_TLMM_SNAPSHOT *out,
 PAD2_TLMM_SNAPSHOT_DIAG *diag){
 PAD2_TLMM_SNAPSHOT s={0};
 if(out)*out=s;
 if(diag){diag->Pass=0;diag->Pin=UINT32_MAX;diag->ReaderStatus=0;}
 if(!r||!r->ReadPin||!r->ReadGeneration||!out||!diag)return Pad2TlmmSnapshotInvalid;
 uint64_t generation=0,status=r->ReadGeneration(r->Context,&generation);
 diag->ReaderStatus=status;
 if(status)return Pad2TlmmSnapshotReadFailed;
 if(!generation)return Pad2TlmmSnapshotNotReady;
 s.Generation=generation;
 for(unsigned pass=1;pass<=2;pass++){
  diag->Pass=pass;
  for(unsigned i=0;i<PAD2_TLMM_TOUCH_PINS;i++){
   uint32_t control=0,io=0,pin=Pad2TlmmTouchPin(i);
   diag->Pin=pin;status=r->ReadPin(r->Context,pin,&control,&io);
   diag->ReaderStatus=status;
   if(status)return Pad2TlmmSnapshotReadFailed;
   if(pass==1){s.Pins[i].Pin=pin;s.Pins[i].Control=control;
    s.Pins[i].IoFirst=io;s.Pins[i].IoLast=io;}
   else{
    if(s.Pins[i].Control!=control || ((s.Pins[i].IoFirst^io)&~UINT32_C(1)))
     return Pad2TlmmSnapshotUnstable;
    s.Pins[i].IoLast=io;
   }
  }
  diag->Pin=UINT32_MAX;generation=0;
  status=r->ReadGeneration(r->Context,&generation);diag->ReaderStatus=status;
  if(status)return Pad2TlmmSnapshotReadFailed;
  if(generation!=s.Generation)return Pad2TlmmSnapshotGenerationChanged;
 }
 diag->Pass=3;s.Valid=1;*out=s;
 return Pad2TlmmSnapshotOk;
}
#endif

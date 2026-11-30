/* Read-only managed boot-entry import. Does not create EFI variables or write
 * storage. Caller retains both buffers while using the returned registry views.
 * File adapter must distinguish NOT_FOUND from all other I/O failures and must
 * enforce exactly 64 KiB per slot, including EOF. A missing slot is zero-filled.
 */
#ifndef PAD2_BOOT_IMPORT_H
#define PAD2_BOOT_IMPORT_H
#include "Pad2BootSelection.h"
enum Pad2ImportRead { Pad2ImportReadOk, Pad2ImportReadMissing, Pad2ImportReadError };
enum Pad2ImportStatus {
  Pad2ImportOk, Pad2ImportAbsent, Pad2ImportIoError, Pad2ImportCorrupt,
  Pad2ImportConflict, Pad2ImportNeedsWritableBootNext, Pad2ImportInvalid
};
typedef struct {
  PAD2_BOOT_REGISTRY Registry;
  uint64_t Generation;
  unsigned Slot, Count, Sequence[PAD2_STORE_MAX_OPTIONS];
} PAD2_BOOT_IMPORT;

static enum Pad2ImportStatus Pad2BootImportReadOnly(
  const uint8_t slots[2][PAD2_STORE_SLOT_BYTES],
  const enum Pad2ImportRead reads[2],PAD2_BOOT_IMPORT *out) {
  if(!out)return Pad2ImportInvalid;
  /* Never leave a previous successful registry usable after a failed import. */
  memset(out,0,sizeof(*out));
  if(!slots || !reads)return Pad2ImportInvalid;
  for(unsigned i=0;i<2;++i) {
    if(reads[i]==Pad2ImportReadError)return Pad2ImportIoError;
    if(reads[i]!=Pad2ImportReadOk && reads[i]!=Pad2ImportReadMissing)return Pad2ImportInvalid;
    if(reads[i]==Pad2ImportReadMissing && !Pad2BsZero(slots[i],PAD2_STORE_SLOT_BYTES))
      return Pad2ImportInvalid;
  }
  if(reads[0]==Pad2ImportReadMissing && reads[1]==Pad2ImportReadMissing)return Pad2ImportAbsent;
  int selected=Pad2BootStoreChoose(slots[0],slots[1]);
  if(selected==-2)return Pad2ImportConflict;
  if(selected<0)return Pad2ImportCorrupt;
  PAD2_STORE_RECORD record;PAD2_BOOT_IMPORT result={0};
  if(!Pad2BootStoreRecord(slots[selected],PAD2_STORE_SLOT_BYTES,&record) ||
     !Pad2BootRegistryParse(record.Payload,record.PayloadBytes,&result.Registry))
    return Pad2ImportCorrupt;
  /* Do not ignore BootNext or fall back to an older generation containing no
   * BootNext. The caller reports unsupported persistence and keeps recovery UI. */
  if(result.Registry.HasNext)return Pad2ImportNeedsWritableBootNext;
  int count=Pad2BootSequence(&result.Registry,0,result.Sequence);
  if(count<0)return Pad2ImportCorrupt;
  result.Count=(unsigned)count;result.Slot=(unsigned)selected;
  result.Generation=record.Generation;*out=result;return Pad2ImportOk;
}
#endif

/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Transaction protocol for two independent preallocated slots. No file/device
 * backend is supplied. Flush must order and durably persist prior writes; the
 * backend must not damage the other slot or metadata when a write is interrupted.
 */
#ifndef PAD2_BOOT_STORE_IO_H
#define PAD2_BOOT_STORE_IO_H
#include "Pad2BootStore.h"

typedef struct {
  void *Context;
  int (*Read)(void *,unsigned,size_t,uint8_t *,size_t);
  int (*Write)(void *,unsigned,size_t,const uint8_t *,size_t);
  int (*Flush)(void *);
} PAD2_STORE_IO;
enum Pad2StoreStatus {
  Pad2StoreOk, Pad2StoreInvalid, Pad2StoreReadError, Pad2StoreConflict,
  Pad2StoreUninitialized, Pad2StoreGenerationExhausted, Pad2StoreWriteError,
  Pad2StoreFlushError, Pad2StoreVerifyError
};
static void Pad2BsPut32(uint8_t *p,uint32_t n) {
  for (unsigned i=0;i<4;++i) p[i]=(uint8_t)(n>>(8*i));
}
static void Pad2BsPut64(uint8_t *p,uint64_t n) {
  for (unsigned i=0;i<8;++i) p[i]=(uint8_t)(n>>(8*i));
}
static int Pad2BootStoreEncode(uint8_t *slot,const uint8_t *payload,size_t n,
                               uint64_t generation) {
  PAD2_BOOT_REGISTRY registry;
  if (!slot || !generation || !Pad2BootRegistryParse(payload,n,&registry)) return 0;
  memset(slot,0,PAD2_STORE_SLOT_BYTES);
  memcpy(slot,"PAD2BST1",8); Pad2BsPut32(slot+8,1);
  Pad2BsPut32(slot+12,(uint32_t)n); Pad2BsPut64(slot+16,generation);
  uint32_t pcrc=Pad2BsCrc32(payload,n); Pad2BsPut32(slot+24,pcrc);
  uint32_t hcrc=Pad2BsCrc32(slot,28); Pad2BsPut32(slot+28,hcrc);
  memcpy(slot+32,payload,n);
  uint8_t *end=slot+PAD2_STORE_BODY_BYTES;
  memcpy(end,"PD2DONE1",8); Pad2BsPut64(end+8,generation);
  Pad2BsPut32(end+16,hcrc); Pad2BsPut32(end+20,pcrc);
  Pad2BsPut32(end+24,Pad2BsCrc32(end,24)); return 1;
}

/* Caller owns 3 separate slot-sized work buffers and an immutable payload that
 * does not overlap them. I/O callback zero means success. Single writer only.
 * allowInitialize explicitly permits creation only when both slots are zero.
 * On any error the caller MUST NOT launch a pending one-time BootNext choice.
 */
static enum Pad2StoreStatus
Pad2BootStoreCommit(const PAD2_STORE_IO *io,const uint8_t *payload,size_t n,
                    int allowInitialize,uint8_t work[3][PAD2_STORE_SLOT_BYTES]) {
  PAD2_BOOT_REGISTRY registry;
  if (!io || !io->Read || !io->Write || !io->Flush || !work ||
      !Pad2BootRegistryParse(payload,n,&registry)) return Pad2StoreInvalid;
  for (unsigned i=0;i<2;++i)
    if (io->Read(io->Context,i,0,work[i],PAD2_STORE_SLOT_BYTES)) return Pad2StoreReadError;
  int selected=Pad2BootStoreChoose(work[0],work[1]);
  uint64_t generation=1; unsigned target=0;
  if (selected==-2) return Pad2StoreConflict;
  if (selected==-1) {
    if (!allowInitialize || !Pad2BsZero(work[0],PAD2_STORE_SLOT_BYTES) ||
        !Pad2BsZero(work[1],PAD2_STORE_SLOT_BYTES)) return Pad2StoreUninitialized;
  } else {
    PAD2_STORE_RECORD r;
    if (!Pad2BootStoreRecord(work[selected],PAD2_STORE_SLOT_BYTES,&r)) return Pad2StoreInvalid;
    if (r.Generation==UINT64_MAX) return Pad2StoreGenerationExhausted;
    generation=r.Generation+1; target=(unsigned)selected^1;
  }
  if (!Pad2BootStoreEncode(work[2],payload,n,generation)) return Pad2StoreInvalid;
  /* Retire the target's old commit before replacing its body. */
  memset(work[target],0,PAD2_STORE_SLOT_BYTES-PAD2_STORE_BODY_BYTES);
  if (io->Write(io->Context,target,PAD2_STORE_BODY_BYTES,work[target],
                PAD2_STORE_SLOT_BYTES-PAD2_STORE_BODY_BYTES)) return Pad2StoreWriteError;
  if (io->Flush(io->Context)) return Pad2StoreFlushError;
  if (io->Write(io->Context,target,0,work[2],PAD2_STORE_BODY_BYTES)) return Pad2StoreWriteError;
  if (io->Flush(io->Context)) return Pad2StoreFlushError;
  if (io->Write(io->Context,target,PAD2_STORE_BODY_BYTES,work[2]+PAD2_STORE_BODY_BYTES,
                PAD2_STORE_SLOT_BYTES-PAD2_STORE_BODY_BYTES)) return Pad2StoreWriteError;
  if (io->Flush(io->Context)) return Pad2StoreFlushError;
  if (io->Read(io->Context,target,0,work[target],PAD2_STORE_SLOT_BYTES)) return Pad2StoreReadError;
  if (memcmp(work[target],work[2],PAD2_STORE_SLOT_BYTES)) return Pad2StoreVerifyError;
  return Pad2StoreOk;
}
#endif

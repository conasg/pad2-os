/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Offline managed-store prototype. This does not implement runtime SetVariable.
 * Two preallocated slots require a separately qualified durable I/O backend.
 */
#ifndef PAD2_BOOT_STORE_H
#define PAD2_BOOT_STORE_H
#ifdef PAD2_EFI_BUILD
#include <Library/BaseMemoryLib.h>
#define memcpy(D,S,N) CopyMem((D),(S),(N))
#define memcmp(A,B,N) CompareMem((A),(B),(N))
#define memset(D,V,N) SetMem((D),(N),(V))
#else
#include <string.h>
#endif
#include "Pad2LoadOption.h"
#define PAD2_STORE_SLOT_BYTES 65536u
#define PAD2_STORE_BODY_BYTES 61440u
#define PAD2_STORE_MAX_OPTIONS 32u

typedef struct {
  const uint8_t *Option[PAD2_STORE_MAX_OPTIONS];
  uint32_t OptionBytes[PAD2_STORE_MAX_OPTIONS];
  uint16_t Number[PAD2_STORE_MAX_OPTIONS], Order[PAD2_STORE_MAX_OPTIONS];
  unsigned Count, OrderCount, HasNext, HasTimeout;
  uint16_t Next, Timeout;
} PAD2_BOOT_REGISTRY;
typedef struct {
  uint64_t Generation;
  const uint8_t *Payload;
  size_t PayloadBytes;
} PAD2_STORE_RECORD;

static uint64_t Pad2Bs64(const uint8_t *p) {
  return (uint64_t)Pad2Lo32(p) | (uint64_t)Pad2Lo32(p+4)<<32;
}
static uint32_t Pad2BsCrc32(const uint8_t *p, size_t n) {
  uint32_t crc=0xffffffffu;
  for (size_t i=0;i<n;++i) {
    crc^=p[i];
    for (unsigned bit=0;bit<8;++bit)
      crc=(crc>>1) ^ (0xedb88320u & (0u-(crc&1)));
  }
  return ~crc;
}
static int Pad2BsZero(const uint8_t *p, size_t n) {
  for (size_t i=0;i<n;++i) if (p[i]) return 0;
  return 1;
}

/* Snapshot TLVs: kind/number uint16, byte count uint32, data padded to 4 bytes.
 * 1=BootOrder, 2=BootNext, 3=Timeout, 4=Boot#### (standard EFI_LOAD_OPTION data).
 * Missing BootOrder references are preserved and skipped during selection, just
 * as deleted/unavailable options can exist in firmware. Duplicate variables or
 * order numbers, unknown snapshot kinds and nonzero padding fail validation.
 */
static int Pad2BootRegistryParse(const uint8_t *p, size_t n,
                                 PAD2_BOOT_REGISTRY *registry) {
  if (!p || !registry || n>PAD2_STORE_BODY_BYTES-32) return 0;
  PAD2_BOOT_REGISTRY r={0}; size_t at=0; int hasOrder=0;
  while (at<n) {
    if (n-at<8) return 0;
    unsigned kind=Pad2Lo16(p+at), number=Pad2Lo16(p+at+2);
    size_t len=Pad2Lo32(p+at+4); at+=8;
    if (len>n-at) return 0;
    size_t pad=(4-(len&3))&3;
    if (pad>n-at-len || !Pad2BsZero(p+at+len,pad)) return 0;
    if (kind==1) {
      if (number || hasOrder || (len&1) || len>2*PAD2_STORE_MAX_OPTIONS) return 0;
      hasOrder=1; r.OrderCount=(unsigned)(len/2);
      for (unsigned i=0;i<r.OrderCount;++i) {
        r.Order[i]=Pad2Lo16(p+at+2*i);
        for (unsigned j=0;j<i;++j) if (r.Order[j]==r.Order[i]) return 0;
      }
    } else if (kind==2 || kind==3) {
      if (number || len!=2) return 0;
      if (kind==2) {
        if (r.HasNext) return 0;
        r.HasNext=1; r.Next=Pad2Lo16(p+at);
      } else {
        if (r.HasTimeout) return 0;
        r.HasTimeout=1; r.Timeout=Pad2Lo16(p+at);
      }
    } else if (kind==4) {
      if (r.Count==PAD2_STORE_MAX_OPTIONS) return 0;
      for (unsigned i=0;i<r.Count;++i) if (r.Number[i]==number) return 0;
      PAD2_LOAD_OPTION_VIEW v;
      if (!Pad2LoadOptionView(p+at,len,&v)) return 0;
      r.Number[r.Count]=(uint16_t)number; r.Option[r.Count]=p+at;
      r.OptionBytes[r.Count++]=(uint32_t)len;
    } else return 0;
    at+=len+pad;
  }
  if (!hasOrder) return 0;
  *registry=r; return 1;
}

/* Full slot validation, including zero padding. CRC detects accidental/torn
 * writes, not malicious modification. A signed/authenticated store is separate.
 */
static int Pad2BootStoreRecord(const uint8_t *slot, size_t n,
                               PAD2_STORE_RECORD *record) {
  if (!slot || !record || n!=PAD2_STORE_SLOT_BYTES ||
      memcmp(slot,"PAD2BST1",8) || Pad2Lo32(slot+8)!=1) return 0;
  size_t len=Pad2Lo32(slot+12);
  uint64_t generation=Pad2Bs64(slot+16);
  uint32_t payloadCrc=Pad2Lo32(slot+24), headerCrc=Pad2Lo32(slot+28);
  if (!generation || len>PAD2_STORE_BODY_BYTES-32 ||
      Pad2BsCrc32(slot,28)!=headerCrc ||
      Pad2BsCrc32(slot+32,len)!=payloadCrc ||
      !Pad2BsZero(slot+32+len,PAD2_STORE_BODY_BYTES-32-len)) return 0;
  const uint8_t *end=slot+PAD2_STORE_BODY_BYTES;
  if (memcmp(end,"PD2DONE1",8) || Pad2Bs64(end+8)!=generation ||
      Pad2Lo32(end+16)!=headerCrc || Pad2Lo32(end+20)!=payloadCrc ||
      Pad2Lo32(end+24)!=Pad2BsCrc32(end,24) ||
      !Pad2BsZero(end+28,PAD2_STORE_SLOT_BYTES-PAD2_STORE_BODY_BYTES-28)) return 0;
  PAD2_BOOT_REGISTRY registry;
  if (!Pad2BootRegistryParse(slot+32,len,&registry)) return 0;
  PAD2_STORE_RECORD r={generation,slot+32,len}; *record=r; return 1;
}

/* -1=no valid record, -2=conflicting equal generations, otherwise slot index.
 * A writer must refuse generation wrap and must never overwrite the chosen slot.
 */
static int Pad2BootStoreChoose(const uint8_t *a, const uint8_t *b) {
  PAD2_STORE_RECORD ra,rb;
  int va=Pad2BootStoreRecord(a,PAD2_STORE_SLOT_BYTES,&ra);
  int vb=Pad2BootStoreRecord(b,PAD2_STORE_SLOT_BYTES,&rb);
  if (!va) return vb ? 1 : -1;
  if (!vb) return 0;
  if (ra.Generation==rb.Generation)
    return memcmp(a,b,PAD2_STORE_SLOT_BYTES) ? -2 : 0;
  return ra.Generation>rb.Generation ? 0 : 1;
}
#endif

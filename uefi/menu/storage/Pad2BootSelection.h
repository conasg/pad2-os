/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Managed boot-selection prototype. Backend durability and EFI execution are
 * explicit integration obligations, not implemented by this pure policy layer.
 */
#ifndef PAD2_BOOT_SELECTION_H
#define PAD2_BOOT_SELECTION_H
#include "Pad2BootStore.h"

static int Pad2BootFind(const PAD2_BOOT_REGISTRY *r,uint16_t number) {
  for (unsigned i=0;i<r->Count;++i) if (r->Number[i]==number) return (int)i;
  return -1;
}

/* Return ordered option indexes, at most once each for this boot session.
 * Explicit BootNext may name an inactive/application entry (as the retained
 * Mu BDS path does); BootOrder requires ACTIVE and CATEGORY_BOOT. A failed
 * one-time deletion prevents automatic launch until an operator resolves it.
 */
static int Pad2BootSequence(const PAD2_BOOT_REGISTRY *r,int nextConsumed,
                            unsigned indexes[PAD2_STORE_MAX_OPTIONS]) {
  if (!r || !indexes || r->Count>PAD2_STORE_MAX_OPTIONS ||
      r->OrderCount>PAD2_STORE_MAX_OPTIONS || (r->HasNext && !nextConsumed))
    return -1;
  unsigned count=0;
  if (r->HasNext) {
    int index=Pad2BootFind(r,r->Next);
    if (index>=0) indexes[count++]=(unsigned)index;
  }
  for (unsigned i=0;i<r->OrderCount;++i) {
    int index=Pad2BootFind(r,r->Order[i]);
    if (index<0) continue;
    unsigned found=0;
    for (unsigned j=0;j<count;++j) if (indexes[j]==(unsigned)index) found=1;
    if (found) continue;
    PAD2_LOAD_OPTION_VIEW v;
    if (!Pad2LoadOptionView(r->Option[index],r->OptionBytes[index],&v)) return -1;
    if (Pad2LoadOptionAutoBoot(&v)) indexes[count++]=(unsigned)index;
  }
  return (int)count;
}

/* Produce the next snapshot before attempting BootNext. Output must be a
 * separate buffer of capacity >= n. Caller commits it durably and verifies it
 * before passing nextConsumed=1. The original snapshot supplies this boot's
 * choice; the new snapshot ensures a reset cannot repeat it as BootNext.
 */
static inline int Pad2BootRemoveNext(const uint8_t *p,size_t n,uint8_t *out,
                              size_t capacity,size_t *written) {
  PAD2_BOOT_REGISTRY r;
  if (!out || !written || capacity<n || !Pad2BootRegistryParse(p,n,&r)) return 0;
  size_t at=0,dest=0;
  while (at<n) {
    size_t len=Pad2Lo32(p+at+4);
    size_t bytes=8+len+((4-(len&3))&3);
    if (Pad2Lo16(p+at)!=2) {
      memcpy(out+dest,p+at,bytes); dest+=bytes;
    }
    at+=bytes;
  }
  *written=dest; return 1;
}
#endif

/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Bounded views of standard EFI_LOAD_OPTION bytes; no allocation or I/O.
 * Preserve unknown device-path nodes and OptionalData. Parsing is not proof
 * that an image is trusted, resolvable, compatible or executable.
 */
#ifndef PAD2_LOAD_OPTION_H
#define PAD2_LOAD_OPTION_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
  uint32_t Attributes;
  size_t DescriptionOffset, DescriptionBytes;
  size_t FilePathOffset, FilePathBytes, OptionalOffset, OptionalBytes;
} PAD2_LOAD_OPTION_VIEW;

static uint16_t Pad2Lo16(const uint8_t *p) {
  return (uint16_t)p[0] | (uint16_t)p[1]<<8;
}
static uint32_t Pad2Lo32(const uint8_t *p) {
  return (uint32_t)Pad2Lo16(p) | (uint32_t)Pad2Lo16(p+2)<<16;
}
/* Returns bytes through the UTF-16 terminator, or zero on invalid/truncated
 * input. No wchar_t alignment or host-endian assumption; surrogate pairs checked.
 */
static size_t Pad2LoStringBytes(const uint8_t *p, size_t n) {
  size_t at=0;
  while (n-at >= 2) {
    uint16_t c=Pad2Lo16(p+at); at+=2;
    if (!c) return at;
    if (c>=0xdc00 && c<=0xdfff) return 0;
    if (c>=0xd800 && c<=0xdbff) {
      if (n-at<2) return 0;
      c=Pad2Lo16(p+at); at+=2;
      if (c<0xdc00 || c>0xdfff) return 0;
    }
  }
  return 0;
}

/* A FilePathList can contain multiple device paths and multi-instance paths.
 * Every instance must contain a node and the list must end with End Entire.
 * Unknown non-end nodes are preserved structurally for future resolvers.
 */
static int Pad2LoPathListValid(const uint8_t *p, size_t n) {
  size_t at=0; unsigned nodes=0; int ended=0;
  if (!n) return 0;
  while (at<n) {
    if (n-at<4) return 0;
    unsigned type=p[at], sub=p[at+1];
    size_t len=Pad2Lo16(p+at+2);
    if (len<4 || len>n-at || !type) return 0;
    ended=0;
    if (type==0x7f) {
      if (len!=4 || !nodes || (sub!=1 && sub!=0xff)) return 0;
      ended=sub==0xff; nodes=0;
    } else {
      if (++nodes>1024) return 0;
      /* File path nodes contain a terminated UTF-16 string, including NUL. */
      if (type==4 && sub==4 &&
          (len<6 || ((len-4)&1) || Pad2LoStringBytes(p+at+4,len-4)!=len-4))
        return 0;
      if (type==4 && sub==1 && len!=42) return 0;
    }
    at+=len;
  }
  return ended;
}

static int Pad2LoadOptionView(const uint8_t *p, size_t n,
                             PAD2_LOAD_OPTION_VIEW *view) {
  if (!p || !view || n<8 || n>65536) return 0;
  size_t desc=Pad2LoStringBytes(p+6,n-6);
  if (!desc) return 0;
  size_t path=6+desc, pathBytes=Pad2Lo16(p+4);
  if (pathBytes>n-path || !Pad2LoPathListValid(p+path,pathBytes)) return 0;
  PAD2_LOAD_OPTION_VIEW v={Pad2Lo32(p),6,desc,path,pathBytes,
                         path+pathBytes,n-path-pathBytes};
  *view=v;
  return 1;
}

static int Pad2LoadOptionAutoBoot(const PAD2_LOAD_OPTION_VIEW *view) {
  /* Hidden entries may still be in BootOrder. Application category is not an
   * ordinary automatic boot entry. Unknown attributes remain preserved. */
  return view && (view->Attributes&1) && !(view->Attributes&0x1f00);
}
#endif

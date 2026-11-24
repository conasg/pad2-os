#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uintptr_t UINTN;
typedef uint64_t UINT64;
typedef uint32_t UINT32;
typedef uint8_t UINT8;
typedef char CHAR8;
typedef struct {uint32_t Data1;uint16_t Data2,Data3;uint8_t Data4[8];} EFI_GUID;
#define STATIC static
#define CONST const
#define VOID void
static UINTN framebuffer;
static size_t flushCalls,cacheLines,barriers,lineSize=64;
static void flush(volatile UINT32 *row,UINTN bytes) {
  UINTN at=(UINTN)row,begin=at&~(lineSize-1),end=at+bytes;
  assert(at>=framebuffer && end<=framebuffer+600*12000);
  ++flushCalls;
  for (;begin<end;begin+=lineSize) ++cacheLines;
}
#define PAD2_FB_BASE framebuffer
#define PAD2_TRACE_FLUSH_ROW(P,N) flush((P),(N))
#define PAD2_TRACE_BARRIER() (++barriers)
#define Pad2TraceText OriginalText
#define Pad2TraceHex OriginalHex
#define Pad2Trace OriginalTrace
#define Pad2TraceDriver OriginalDriver
#include "../Pad2DxeTrace.h"
#undef Pad2TraceText
#undef Pad2TraceHex
#undef Pad2Trace
#undef Pad2TraceDriver
#undef PAD2_DXE_TRACE_H
#include "Pad2DxeTrace.rows.h"

int main(void) {
  const size_t bytes=600*12000;
  uint8_t *a=aligned_alloc(256,bytes),*b=aligned_alloc(256,bytes);
  assert(a && b);
  EFI_GUID guid={0x01234567,0x89ab,0xcdef,{0xff,0xee,0xdd,0xcc,0xbb,0xaa,0x99,0x88}};
  unsigned cases=0;
  for (lineSize=32;lineSize<=256;lineSize*=2) {
    memset(a,0xa5,bytes); memset(b,0xa5,bytes);
    framebuffer=(UINTN)a; flushCalls=cacheLines=barriers=0;
    OriginalDriver(0x42,&guid,0x8000000000000005ULL);
    size_t oldCalls=flushCalls,oldLines=cacheLines,oldBarriers=barriers;
    framebuffer=(UINTN)b; flushCalls=cacheLines=barriers=0;
    Pad2TraceDriver(0x42,&guid,0x8000000000000005ULL);
    assert(!memcmp(a,b,bytes));
    assert(flushCalls==144 && oldCalls==6336 && barriers==oldBarriers && barriers==3);
    assert(cacheLines<oldLines);
    printf("line=%zu: same pixels/barriers; flush calls %zu -> %zu; cache-line operations %zu -> %zu\n",
           lineSize,oldCalls,flushCalls,oldLines,cacheLines);
    ++cases;
    char text[44];
    for (unsigned seed=0;seed<16;++seed) {
      for (unsigned i=0;i<44;++i) text[i]=(char)(seed*16+i);
      framebuffer=(UINTN)a; OriginalText(320,text);
      framebuffer=(UINTN)b; Pad2TraceText(320,text);
      assert(!memcmp(a,b,bytes)); ++cases;
    }
  }
  free(a); free(b);
  printf("PASS: %u full-frame comparisons including unknown glyphs and cache-line sizes; ASan/UBSan\n",cases);
  return 0;
}

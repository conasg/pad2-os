/* Host tests of the production payload/container validators using real headers. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uint64_t UINT64;
typedef uint32_t UINT32;
typedef uint8_t UINT8;
#include "Pad2Payload.h"

int main(int argc, char **argv) {
  assert(argc > 1);
  for (int arg = 1; arg < argc; ++arg) {
    PAD2_RAM_HEADER original, h;
    FILE *f = fopen(argv[arg], "rb");
    assert(f && fread(&original, 1, sizeof(original), f) == sizeof(original));
    assert(fgetc(f) == EOF && fclose(f) == 0);
    const UINT64 capacity = 0xA800000 - PAD2_PAYLOAD_OFFSET;
    assert(Pad2ContainerValid(0xA8080000, 0xA800000));
    assert(Pad2PayloadValid(&original, capacity));
    for (unsigned test = 0; test < 13; ++test) {
      h = original;
      switch (test) {
        case 0: h.Magic[0] ^= 1; break;
        case 1: h.TotalSize = capacity + 1; break;
        case 2: h.KernelOffset = sizeof(h) - 1; break;
        case 3: h.InitrdSize = 0; break;
        case 4: h.KernelSize = UINT64_MAX; break;
        case 5: h.KernelSize = h.DtbOffset - h.KernelOffset + 1; break;
        case 6: h.DtbOffset |= 1; break;
        case 7: h.CommandOffset |= 1; break;
        case 8: h.AndroidOffset |= 1; break;
        case 9: h.SavedFdtOffset |= 1; break;
        case 10: h.SavedFdtCapacity = 0x200001; break;
        case 11: h.CommandSize = 8194; break;
        case 12: h.CommandSize = 3; break;
      }
      assert(!Pad2PayloadValid(&h, capacity));
    }
    /* The external-Linux format must keep all Android safety checks and
     * reject every nonzero legacy Linux descriptor independently. */
    h=original; h.Magic[7]='3';
    h.KernelOffset=h.KernelSize=h.DtbOffset=h.DtbSize=0;
    h.InitrdOffset=h.InitrdSize=h.CommandOffset=h.CommandSize=0;
    assert(Pad2PayloadValid(&h,capacity));
    PAD2_RAM_HEADER external=h;
    for(unsigned i=0;i<8;++i) {
      h=external;
      UINT64 one=1;
      memcpy((UINT8 *)&h+16+i*8,&one,8);
      assert(!Pad2PayloadValid(&h,capacity));
    }
    for(unsigned i=0;i<11;++i) {
      h=external;
      switch(i) {
        case 0: h.AndroidSize=0; break;
        case 1: h.AndroidSize=UINT64_MAX; break;
        case 2: h.AndroidOffset=UINT64_MAX; break;
        case 3: h.AndroidOffset|=1; break;
        case 4: h.SavedFdtOffset|=1; break;
        case 5: h.SavedFdtCapacity=0; break;
        case 6: h.SavedFdtCapacity=0x200001; break;
        case 7: h.SavedFdtOffset=h.AndroidOffset; break;
        case 8: h.SavedFdtOffset=UINT64_MAX-7; break;
        case 9: h.TotalSize=capacity+1; break;
        case 10: h.Magic[7]='4'; break;
      }
      assert(!Pad2PayloadValid(&h,capacity));
    }
  }
  assert(!Pad2ContainerValid(0xA7FFF000,0xA800000));
  assert(!Pad2ContainerValid(0xB8000000,0xA800000));
  assert(!Pad2ContainerValid(0xA8080001,0xA800000));
  assert(!Pad2ContainerValid(0xA8080000,PAD2_PAYLOAD_OFFSET));
  assert(!Pad2ContainerValid(0xA8080000,UINT64_MAX));
  assert(Pad2Be32((const UINT8 *)"\xd0\x0d\xfe\xed") == 0xd00dfeed);
  puts("PASS: real payload headers, overlap/overflow/alignment/size rejection and native container bounds");
  return 0;
}

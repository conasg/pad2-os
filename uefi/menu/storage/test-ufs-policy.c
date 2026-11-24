/* Offline command policy against envelopes from original vendor constructors. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "Pad2UfsReadPolicy.h"

int main(int argc, char **argv) {
  assert(argc == 2);
  FILE *f=fopen(argv[1],"rb"); assert(f);
  uint8_t request[200], changed[200]; unsigned count=0, rejects=0;
  int expected;
  while ((expected=fgetc(f)) != EOF) {
    assert(fread(request,1,sizeof(request),f)==sizeof(request));
    assert((int)Pad2UfsClassifyRequest(request,sizeof(request)) == expected);
    ++count;
    for (size_t size=0; size<sizeof(request); ++size)
      assert(Pad2UfsClassifyRequest(request,size)==Pad2UfsDeny);
    assert(Pad2UfsClassifyRequest(request,201)==Pad2UfsDeny);
    assert(Pad2UfsClassifyRequest(NULL,200)==Pad2UfsDeny);
    /* Unexpected transport types, DMA direction, extension and command set. */
    const unsigned offsets[]={1,72,73,76,77,80,81,82,83,108};
    for (unsigned i=0; i<sizeof(offsets)/sizeof(offsets[0]); ++i) {
      for (unsigned value=0; value<256; ++value) {
        memcpy(changed,request,sizeof(request)); changed[offsets[i]]=value;
        int result=Pad2UfsClassifyRequest(changed,sizeof(changed));
        if (!result) ++rejects;
        /* No accepted request can carry data-out DMA, an unknown UPIU type,
         * an alternate command set, or an outgoing payload extension. */
        if (result) {
          assert(changed[1]!=1 && changed[1]<=2);
          assert(changed[72]==0 || changed[72]==1 || changed[72]==0x16);
          assert(!changed[76] && !changed[80] && !changed[81] &&
                 !changed[82] && !changed[83] && !changed[108]);
        }
      }
    }
    /* Enumerate all SCSI opcodes and query op/id pairs, with every other
     * field retained from the real constructor. Only the explicit set passes. */
    for (unsigned op=0; op<256; ++op) {
      memcpy(changed,request,sizeof(request)); changed[92]=op;
      if (request[72]==0x16) {
        for (unsigned id=0; id<256; ++id) {
          changed[93]=id;
          if (Pad2UfsClassifyRequest(changed,200))
            assert(op==1 || op==3 || op==5 || (op==6 && id==1));
        }
      } else if (request[72]==1 && Pad2UfsClassifyRequest(changed,200)) {
        assert(op==0 || op==3 || op==0x12 || op==0x1b || op==0x28);
      }
    }
  }
  assert(!ferror(f) && fclose(f)==0 && count==20);
  printf("PASS: %u original vendor envelopes, truncated inputs, exhaustive opcode/id and transport-field mutations (%u rejected)\n",count,rejects);
  return 0;
}

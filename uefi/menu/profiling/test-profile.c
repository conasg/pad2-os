/* Host test: bounded recording, pending-driver snapshots and C/Python wire ABI. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stddef.h>
#include <string.h>
typedef uint64_t UINT64;
typedef uint32_t UINT32;
typedef struct { uint32_t Data1; uint16_t Data2, Data3; uint8_t Data4[8]; } EFI_GUID;
#define STATIC static
#define CONST const
#define VOID void
#define PAD2_PROFILE_HOST
#include "Pad2BootProfile.h"

_Static_assert(sizeof(PAD2_PROFILE_RECORD) == 64, "record wire size");
_Static_assert(offsetof(PAD2_BOOT_PROFILE, Records) == 104, "header wire size");

int main(int argc, char **argv) {
  static struct { UINT64 Before; PAD2_BOOT_PROFILE Data; UINT64 After; } guarded;
  PAD2_BOOT_PROFILE *p = &guarded.Data;
  EFI_GUID guid = {0x12345678,0x9abc,0xdef0,{1,2,3,4,5,6,7,8}};
  UINT32 i, n;
  guarded.Before = guarded.After = 0x123456789abcdef0ULL;
  for (i=0; i<PAD2_PROFILE_CAPACITY; ++i) {
    n=Pad2ProfileBegin(p,0x40,&guid,100+i,1);
    assert(n==i);
    Pad2ProfileFinish(p,n,200+i,2,0);
  }
  assert(Pad2ProfileBegin(p,0x42,&guid,999,1)==PAD2_PROFILE_NONE);
  assert(p->Count==PAD2_PROFILE_CAPACITY && p->Dropped==1);
  Pad2ProfileFinish(p,PAD2_PROFILE_NONE,1000,1,0);
  assert(p->InvalidPairs==0 && p->Records[255].End==455);
  Pad2ProfileFinish(p,255,1000,0,0);
  Pad2ProfileFinish(p,256,1000,0,0);
  assert(p->InvalidPairs==2 && p->Records[255].End==455);
  assert(guarded.Before==guarded.After && guarded.Before==0x123456789abcdef0ULL);
  memset(p,0,sizeof(*p));
  n=Pad2ProfileBegin(p,0x42,&guid,300,2);
  Pad2ProfileFinish(p,n,299,1,0);
  assert(p->InvalidPairs==1 && !p->Records[n].Closed && p->Records[n].End==0);
  /* A synthetic fixture for the independent decoder; never a device measurement. */
  memset(p,0,sizeof(*p));
  p->Signature=PAD2_PROFILE_SIGNATURE;p->Version=1;p->Capacity=PAD2_PROFILE_CAPACITY;
  p->Frequency=1000000;p->ShimEntry=1000;p->SecEntry=1100;p->FirstDispatch=2000;
  p->MenuEntry=8000;p->MenuVisible=9000;p->MenuReady=9500;
  n=Pad2ProfileBegin(p,0x40,&guid,2200,100);Pad2ProfileFinish(p,n,3000,50,0);
  n=Pad2ProfileBegin(p,0x42,&guid,3200,100);Pad2ProfileFinish(p,n,7500,50,0x800000000000000eULL);
  Pad2ProfileBegin(p,0x42,&guid,7700,100); /* BDS is still running the menu. */
  p->TraceTicks=400;p->TraceCalls=5;
  if(argc==2) {
    FILE *f=fopen(argv[1],"wb");
    size_t bytes=offsetof(PAD2_BOOT_PROFILE,Records)+p->Count*sizeof(PAD2_PROFILE_RECORD);
    assert(f && fwrite(p,1,bytes,f)==bytes && fclose(f)==0);
  }
  puts("profile recorder: overflow, invalid completion, pending snapshot and wire ABI passed");
  return 0;
}

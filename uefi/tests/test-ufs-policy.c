/* SPDX-License-Identifier: GPL-2.0-only */
/* Host ASan+UBSan unit test for UFS doorbell write guard & FDT RAM range exclusion. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t  UINT8;
typedef uint32_t UINT32;
typedef uint64_t UINT64;
typedef size_t   UINTN;
typedef int      BOOLEAN;
#define TRUE 1
#define FALSE 0
#define EFI_PAGE_MASK 0xFFFULL

typedef struct {
  UINT64 Address;
  UINT64 Length;
} EFI_MEMORY_RANGE;

/* Mirrors Pad2UfsScsiOpAllowed() in uefi/src/storage/Pad2UfsHc.h */
static BOOLEAN
ScsiOpAllowed (UINT8 Op, BOOLEAN AllowWrite)
{
  switch (Op) {
    case 0x00: case 0x03: case 0x08: case 0x12: case 0x1A: case 0x1B:
    case 0x25: case 0x28: case 0x35: case 0x5A: case 0x88: case 0x91:
    case 0x9E: case 0xA0:
      return TRUE;
    case 0x2A: case 0x8A:
      return AllowWrite;
    default:
      return FALSE;
  }
}

/* Mirrors SubtractReserved() in uefi/mu/caihongPkg/Library/FdtRamManagerLib/FdtRamManagerLib.c */
#define MAX_RAM_RANGES 64
static void
SubtractReserved (EFI_MEMORY_RANGE *Ranges, UINTN *Count, UINT64 ResBase, UINT64 ResLen)
{
  if (ResLen == 0) return;
  UINT64 ResEnd  = (ResBase + ResLen + EFI_PAGE_MASK) & ~EFI_PAGE_MASK;
  ResBase = ResBase & ~EFI_PAGE_MASK;
  if (ResEnd <= ResBase) return;

  for (UINTN I = 0; I < *Count; ) {
    UINT64 Base = Ranges[I].Address;
    UINT64 End  = Base + Ranges[I].Length;
    if (ResEnd <= Base || ResBase >= End) { ++I; continue; }
    if (ResBase <= Base && ResEnd >= End) {
      (*Count)--;
      for (UINTN J = I; J < *Count; ++J) Ranges[J] = Ranges[J + 1];
      continue;
    }
    if (ResBase <= Base) {
      Ranges[I].Address = ResEnd;
      Ranges[I].Length  = End - ResEnd;
      ++I; continue;
    }
    if (ResEnd >= End) {
      Ranges[I].Length = ResBase - Base;
      ++I; continue;
    }
    Ranges[I].Length = ResBase - Base;
    if (*Count < MAX_RAM_RANGES) {
      for (UINTN J = *Count; J > I + 1; --J) Ranges[J] = Ranges[J - 1];
      Ranges[I + 1].Address = ResEnd;
      Ranges[I + 1].Length  = End - ResEnd;
      (*Count)++;
      I += 2;
    } else {
      ++I;
    }
  }
}

int main(void) {
  /* 1. Hardware doorbell SCSI opcode write guard */
  assert(ScsiOpAllowed(0x00, FALSE)); /* TEST UNIT READY */
  assert(ScsiOpAllowed(0x12, FALSE)); /* INQUIRY */
  assert(ScsiOpAllowed(0x1B, FALSE)); /* START STOP UNIT (wake from PowerDown) */
  assert(ScsiOpAllowed(0x25, FALSE)); /* READ CAPACITY(10) */
  assert(ScsiOpAllowed(0x28, FALSE)); /* READ(10) */
  assert(ScsiOpAllowed(0x88, FALSE)); /* READ(16) */
  assert(!ScsiOpAllowed(0x2A, FALSE)); /* WRITE(10) blocked by default */
  assert(!ScsiOpAllowed(0x8A, FALSE)); /* WRITE(16) blocked by default */
  assert(!ScsiOpAllowed(0x42, FALSE)); /* UNMAP always blocked */
  assert(!ScsiOpAllowed(0x04, FALSE)); /* FORMAT UNIT always blocked */
  assert(!ScsiOpAllowed(0x3B, FALSE)); /* WRITE BUFFER always blocked */
  assert(ScsiOpAllowed(0x2A, TRUE));   /* WRITE(10) allowed only when unlocked */
  assert(ScsiOpAllowed(0x8A, TRUE));   /* WRITE(16) allowed only when unlocked */
  assert(!ScsiOpAllowed(0x42, TRUE));  /* UNMAP still blocked even when unlocked */

  /* 2. FDT RAM range subtraction (middle split, head trim, tail trim, full cover, unaligned) */
  EFI_MEMORY_RANGE R[MAX_RAM_RANGES];
  UINTN N = 1;
  R[0].Address = 0x880000000ULL;
  R[0].Length  = 0x280000000ULL; /* 10 GiB: 0x880000000..0xB00000000 */

  /* Middle split (unaligned 0x900000100 + 0x100 -> rounds outward to 0x900000000..0x900001000) */
  SubtractReserved(R, &N, 0x900000100ULL, 0x100ULL);
  assert(N == 2);
  assert(R[0].Address == 0x880000000ULL && R[0].Length == 0x080000000ULL);
  assert(R[1].Address == 0x900001000ULL && R[1].Length == 0x1FFFFF000ULL);

  /* Tail trim: ramoops + memdump (0xAFE5C0000..0xB00000000) */
  SubtractReserved(R, &N, 0xAFE5C0000ULL, 0x001A40000ULL);
  assert(N == 2);
  assert(R[1].Address + R[1].Length == 0xAFE5C0000ULL);

  /* Head trim */
  SubtractReserved(R, &N, 0x880000000ULL, 0x010000000ULL);
  assert(N == 2);
  assert(R[0].Address == 0x890000000ULL && R[0].Length == 0x070000000ULL);

  /* Full cover removes R[0] (0x890000000..0x900000000) without touching R[1] */
  SubtractReserved(R, &N, 0x880000000ULL, 0x080000000ULL);
  assert(N == 1);
  assert(R[0].Address == 0x900001000ULL);

  printf("test-ufs-policy: OK\n");
  return 0;
}

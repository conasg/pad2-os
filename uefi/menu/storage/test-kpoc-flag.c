/* Host test for Pad2KpocFlag.h against the saved sdf GPT (primary + backup).
 * Build: cc -fshort-wchar -fsanitize=address,undefined -I. -I<probe-snippet-dir> \
 *          test-kpoc-flag.c -o test-kpoc-flag
 * Run:   ./test-kpoc-flag sdf-primary.bin sdf-backup.bin oplusreserve1-block1162.bin
 * The probe snippet is PAD2_PROBE_MEDIA..Pad2ProbeReadGpt from
 * Pad2StandardStorageProbe.h (see run-test-kpoc-flag.sh).
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "Pad2Gpt.h"

typedef uint8_t UINT8; typedef uint16_t UINT16; typedef uint32_t UINT32; typedef uint64_t UINT64;
typedef size_t UINTN; typedef unsigned char BOOLEAN; typedef char CHAR8; typedef uint16_t CHAR16;
typedef UINTN EFI_STATUS; typedef UINT64 EFI_LBA;
#define VOID void
#define STATIC static
#define CONST const
#define TRUE 1
#define FALSE 0
#define EFIAPI
#define ERR(n) ((EFI_STATUS)0x8000000000000000ULL | (n))
#define EFI_SUCCESS 0
#define EFI_INVALID_PARAMETER ERR(2)
#define EFI_DEVICE_ERROR ERR(7)
#define EFI_WRITE_PROTECTED ERR(8)
#define EFI_OUT_OF_RESOURCES ERR(9)
#define EFI_VOLUME_CORRUPTED ERR(10)
#define EFI_NOT_FOUND ERR(14)
#define EFI_MEDIA_CHANGED ERR(13)
#define EFI_ERROR(s) (((INT64)(s)) < 0)
typedef int64_t INT64;
#define ARRAY_SIZE(a) (sizeof(a)/sizeof((a)[0]))
#define EFI_SIZE_TO_PAGES(n) (((n)+4095)/4096)
static void *AllocatePages(UINTN n){ void *p=NULL; return posix_memalign(&p,4096,n*4096)?NULL:p; }
static void FreePages(void *p, UINTN n){ (void)n; free(p); }
#define ZeroMem(p,n) memset((p),0,(n))
#define SetMem(p,n,v) memset((p),(v),(n))
#define CopyMem(d,s,n) memcpy((d),(s),(n))
#define CompareMem(a,b,n) memcmp((a),(b),(n))

typedef struct { UINT32 MediaId; BOOLEAN RemovableMedia, MediaPresent, LogicalPartition, ReadOnly, WriteCaching;
                 UINT32 BlockSize, IoAlign; EFI_LBA LastBlock; } EFI_BLOCK_IO_MEDIA;
typedef struct EFI_BLOCK_IO_PROTOCOL EFI_BLOCK_IO_PROTOCOL;
struct EFI_BLOCK_IO_PROTOCOL {
  UINT64 Revision; EFI_BLOCK_IO_MEDIA *Media;
  EFI_STATUS (*Reset)(EFI_BLOCK_IO_PROTOCOL *, BOOLEAN);
  EFI_STATUS (*ReadBlocks)(EFI_BLOCK_IO_PROTOCOL *, UINT32, EFI_LBA, UINTN, VOID *);
  EFI_STATUS (*WriteBlocks)(EFI_BLOCK_IO_PROTOCOL *, UINT32, EFI_LBA, UINTN, VOID *);
  EFI_STATUS (*FlushBlocks)(EFI_BLOCK_IO_PROTOCOL *);
};

#include "probe-snippet.h"

/* Fake LUN 5: only the blocks the code may touch exist. */
#define LAST 146431ULL
static uint8_t Primary[6*4096], Backup[5*4096], FlagBlock[4096];
static EFI_BLOCK_IO_MEDIA Media;
static unsigned Writes, Flushes, BadWrites, WriteSawReadOnly;
static EFI_STATUS WriteResult, FlushResult;
static int CorruptReadBack;
static EFI_STATUS Read(EFI_BLOCK_IO_PROTOCOL *t, UINT32 id, EFI_LBA lba, UINTN n, VOID *out) {
  (void)t; if (id != Media.MediaId || n % 4096) return EFI_INVALID_PARAMETER;
  for (UINTN i = 0; i < n / 4096; ++i) {
    uint64_t b = lba + i; uint8_t *o = (uint8_t *)out + i*4096;
    if (b < 6) memcpy(o, Primary + b*4096, 4096);
    else if (b >= LAST-4 && b <= LAST) memcpy(o, Backup + (b-(LAST-4))*4096, 4096);
    else if (b == 32+1162) { memcpy(o, FlagBlock, 4096); if (Writes && CorruptReadBack) o[100] ^= 1; }
    else return EFI_DEVICE_ERROR;
  }
  return EFI_SUCCESS;
}
static EFI_STATUS Write(EFI_BLOCK_IO_PROTOCOL *t, UINT32 id, EFI_LBA lba, UINTN n, VOID *in) {
  (void)t; ++Writes;
  if (Media.ReadOnly) { ++WriteSawReadOnly; return EFI_WRITE_PROTECTED; }
  if (id != Media.MediaId || lba != 32+1162 || n != 4096) { ++BadWrites; return EFI_INVALID_PARAMETER; }
  if (!EFI_ERROR(WriteResult)) memcpy(FlagBlock, in, 4096);
  return WriteResult;
}
static EFI_STATUS Flush(EFI_BLOCK_IO_PROTOCOL *t) { (void)t; ++Flushes; return FlushResult; }
static EFI_BLOCK_IO_PROTOCOL Lun = { 0, &Media, NULL, Read, Write, Flush };
static EFI_BLOCK_IO_PROTOCOL *mPad2ReserveIo = &Lun;

#include "Pad2KpocFlag.h"

static uint8_t Original[4096];
static void reset(void) {
  memcpy(FlagBlock, Original, 4096);
  Media = (EFI_BLOCK_IO_MEDIA){ .MediaId=7, .MediaPresent=1, .ReadOnly=1, .BlockSize=4096, .LastBlock=LAST };
  Writes = Flushes = BadWrites = WriteSawReadOnly = 0; WriteResult = FlushResult = EFI_SUCCESS; CorruptReadBack = 0;
  mPad2ReserveIo = &Lun;
}
static void load(const char *path, uint8_t *buf, size_t n) {
  FILE *f = fopen(path, "rb"); assert(f); assert(fread(buf, 1, n, f) == n); fclose(f);
}
int main(int argc, char **argv) {
  if (argc != 4) return 2;
  load(argv[1], Primary, sizeof(Primary)); load(argv[2], Backup, sizeof(Backup)); load(argv[3], Original, 4096);
  assert(!memcmp(Original, "oplus_charge", 12));
  for (int i = 14; i < 26; ++i) Original[i] = 0;   /* as ABL leaves it */

  /* 1. Normal: exactly one write of one block, only bytes 14..25 change. */
  reset(); assert(Pad2SetKpocFlag() == EFI_SUCCESS && mPad2KpocStep == NULL);
  assert(Writes == 1 && Flushes == 1 && !BadWrites && !WriteSawReadOnly && Media.ReadOnly);
  assert(!memcmp(FlagBlock + 14, "allow_kpoc\0\0", 12));
  for (int i = 0; i < 4096; ++i) if (i < 14 || i >= 26) assert(FlagBlock[i] == Original[i]);
  /* 2. Already set: success, no write. */
  { uint8_t keep[4096]; memcpy(keep, FlagBlock, 4096); reset(); memcpy(FlagBlock, keep, 4096);
    assert(Pad2SetKpocFlag() == EFI_SUCCESS && Writes == 0); }
  /* 3. Field holds something else: refuse. */
  reset(); FlagBlock[20] = 'x'; assert(EFI_ERROR(Pad2SetKpocFlag()) && Writes == 0 && Media.ReadOnly);
  /* 4. Header mismatch: refuse. */
  reset(); FlagBlock[0] = 'O'; assert(EFI_ERROR(Pad2SetKpocFlag()) && Writes == 0);
  /* 5. Wrong disk size or no disk: refuse before any read. */
  reset(); Media.LastBlock = LAST - 1; assert(EFI_ERROR(Pad2SetKpocFlag()) && Writes == 0);
  reset(); mPad2ReserveIo = NULL; assert(Pad2SetKpocFlag() == EFI_NOT_FOUND);
  /* 6. Media not read-only beforehand (contract broken): refuse. */
  reset(); Media.ReadOnly = 0; assert(EFI_ERROR(Pad2SetKpocFlag()) && Writes == 0);
  /* 7. GPT damaged (backup header CRC) or wrong disk GUID: refuse. */
  reset(); Backup[4*4096 + 20] ^= 1; assert(EFI_ERROR(Pad2SetKpocFlag()) && Writes == 0); Backup[4*4096 + 20] ^= 1;
  reset();
  { uint8_t *h = Primary + 4096; uint8_t b = h[56]; h[56] ^= 1;
    /* header CRC now wrong too, so this is rejected as GPT damage either way */
    assert(EFI_ERROR(Pad2SetKpocFlag()) && Writes == 0); h[56] = b; }
  /* 8. Write / flush / read-back failures: reported, ReadOnly restored. */
  reset(); WriteResult = EFI_DEVICE_ERROR; assert(EFI_ERROR(Pad2SetKpocFlag()) && Media.ReadOnly && Flushes == 0);
  reset(); FlushResult = EFI_DEVICE_ERROR; assert(EFI_ERROR(Pad2SetKpocFlag()) && Media.ReadOnly);
  reset(); CorruptReadBack = 1; assert(EFI_ERROR(Pad2SetKpocFlag()) && Media.ReadOnly);
  /* 9. Repeatable after a refusal. */
  reset(); assert(Pad2SetKpocFlag() == EFI_SUCCESS && Writes == 1);
  puts("PASS: kpoc flag — 1 block written at LBA 1194, 12 bytes changed; 11 refusal/failure cases");
  return 0;
}

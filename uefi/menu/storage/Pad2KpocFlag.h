/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Native UEFI half of "Shut down" with a cable attached (docs/SAFETY.md rule 3b).
 *
 * With USB power the PMIC powers the tablet back on after every shutdown. ABL then
 * starts off-mode charging only if bytes 14..25 of 4 KiB block 1162 of
 * oplusreserve1 hold "allow_kpoc" (after the "oplus_charge" header); it clears
 * them on every boot (LinuxLoader 0x503a0 -> 0x1B15C). Stock Android sets the
 * field at shutdown; this does the same, through the platform's UFS driver
 * (Mu-Silicium UFSDxe.patched.efi with only v47's integration patches; see
 * build-storage-probe.py --stock-ufs-binary integrated) and standard EFI_BLOCK_IO.
 *
 * Only that one block of that one disk is ever written, and only those 12 bytes
 * change. The disk is identified by size and GPT disk GUID; the partition by a
 * full mirrored-GPT validation (Pad2Gpt.h), its name and exact bounds. Every UFS
 * LUN stays Media->ReadOnly except for the duration of the single WriteBlocks.
 * Proof and backup: build/uefi-boot-mode-20261116/kpoc-flag/.
 */
#ifndef PAD2_KPOC_FLAG_H
#define PAD2_KPOC_FLAG_H

#define PAD2_RESERVE_LAST_BLOCK 146431ULL /* sdf: LUN 5, 4 KiB blocks */
#define PAD2_RESERVE_FIRST      32ULL     /* oplusreserve1 */
#define PAD2_RESERVE_LAST       2079ULL
#define PAD2_KPOC_BLOCK         1162ULL   /* within the partition */
#define PAD2_KPOC_OFFSET        14
#define PAD2_KPOC_BYTES         12

STATIC CONST UINT8 mPad2ReserveDiskGuid[16] = {
  0x1f,0x7b,0xaa,0xa6,0xcc,0x6c,0xc7,0x17,0xe6,0x1e,0x42,0x22,0x0c,0x29,0xde,0x7f
};
STATIC CONST CHAR8 mPad2KpocHeader[12] = {'o','p','l','u','s','_','c','h','a','r','g','e'};
STATIC CONST CHAR8 mPad2KpocValue[PAD2_KPOC_BYTES] = {'a','l','l','o','w','_','k','p','o','c',0,0};
STATIC CONST CHAR16 mPad2ReserveName[] = L"oplusreserve1";

/* Human-readable step for a failure report; NULL on success. */
STATIC CONST CHAR8 *mPad2KpocStep;

STATIC EFI_STATUS Pad2KpocFail(CONST CHAR8 *Step, EFI_STATUS Status) {
  mPad2KpocStep = Step;
  return EFI_ERROR(Status) ? Status : EFI_DEVICE_ERROR;
}

STATIC BOOLEAN Pad2KpocIsName(CONST UINT8 *Entry) {
  UINTN I;
  for (I = 0; I < ARRAY_SIZE(mPad2ReserveName); ++I) {
    if ((UINT16)(Entry[56 + 2*I] | (Entry[57 + 2*I] << 8)) != mPad2ReserveName[I]) return FALSE;
  }
  for (I = 56 + sizeof(mPad2ReserveName); I < 128; ++I) if (Entry[I]) return FALSE;
  return TRUE;
}

STATIC EFI_STATUS Pad2SetKpocFlag(VOID) {
  EFI_BLOCK_IO_PROTOCOL *Io = mPad2ReserveIo;
  PAD2_PROBE_MEDIA M;
  PAD2_GPT_IO G;
  PAD2_GPT Gpt;
  PAD2_GPT_WORK *W = NULL;
  UINT8 *Block = NULL, *Check = NULL;
  CONST UINT8 *Found = NULL;
  UINT64 Lba;
  UINT32 I;
  unsigned Failure = 0;
  EFI_STATUS Status = EFI_SUCCESS, Flush;

  mPad2KpocStep = NULL;
  if (Io == NULL || Io->Media == NULL) return Pad2KpocFail("reserve disk not found", EFI_NOT_FOUND);
  ZeroMem(&M, sizeof(M));
  M.Io = Io; M.MediaId = Io->Media->MediaId; M.Last = Io->Media->LastBlock;
  if (M.Last != PAD2_RESERVE_LAST_BLOCK || !Pad2ProbeSameMedia(&M))
    return Pad2KpocFail("reserve disk media", EFI_MEDIA_CHANGED);

  W = AllocatePages(EFI_SIZE_TO_PAGES(sizeof(*W)));
  Block = AllocatePages(1);
  Check = AllocatePages(1);
  if (W == NULL || Block == NULL || Check == NULL) {
    Status = Pad2KpocFail("buffers", EFI_OUT_OF_RESOURCES); goto Done;
  }

  G.Context = &M; G.BlockBytes = 4096; G.LastBlock = M.Last; G.Read = Pad2ProbeReadGpt;
  if (!Pad2GptReadDetailed(&G, W, &Gpt, &Failure)) {
    Status = Pad2KpocFail("reserve disk GPT", EFI_VOLUME_CORRUPTED); goto Done;
  }
  if (CompareMem(Gpt.DiskGuid, mPad2ReserveDiskGuid, 16) != 0) {
    Status = Pad2KpocFail("reserve disk identity", EFI_NOT_FOUND); goto Done;
  }
  for (I = 0; I < Gpt.Count; ++I) {
    CONST UINT8 *E = Gpt.Entries + (UINTN)I * Gpt.EntryBytes;
    if (Pad2BsZero(E, 16) || !Pad2KpocIsName(E)) continue;
    if (Found != NULL) { Status = Pad2KpocFail("duplicate oplusreserve1", EFI_VOLUME_CORRUPTED); goto Done; }
    Found = E;
  }
  if (Found == NULL || Pad2Gpt64(Found + 32) != PAD2_RESERVE_FIRST ||
      Pad2Gpt64(Found + 40) != PAD2_RESERVE_LAST) {
    Status = Pad2KpocFail("oplusreserve1 bounds", EFI_VOLUME_CORRUPTED); goto Done;
  }
  Lba = PAD2_RESERVE_FIRST + PAD2_KPOC_BLOCK;
  if (Lba > PAD2_RESERVE_LAST) { Status = Pad2KpocFail("flag block bounds", EFI_VOLUME_CORRUPTED); goto Done; }

  if (Pad2ProbeReadGpt(&M, Lba, 4096, Block)) { Status = Pad2KpocFail("read flag block", M.LastReadStatus); goto Done; }
  if (CompareMem(Block, mPad2KpocHeader, sizeof(mPad2KpocHeader)) != 0) {
    Status = Pad2KpocFail("flag block header", EFI_VOLUME_CORRUPTED); goto Done;
  }
  if (CompareMem(Block + PAD2_KPOC_OFFSET, mPad2KpocValue, PAD2_KPOC_BYTES) == 0) goto Done; /* already set */
  for (I = 0; I < PAD2_KPOC_BYTES; ++I) {
    if (Block[PAD2_KPOC_OFFSET + I]) { Status = Pad2KpocFail("flag field not empty", EFI_VOLUME_CORRUPTED); goto Done; }
  }
  CopyMem(Check, Block, 4096);
  CopyMem(Block + PAD2_KPOC_OFFSET, mPad2KpocValue, PAD2_KPOC_BYTES);

  /* The one write: same media, one block, at the validated LBA only. */
  if (!Pad2ProbeSameMedia(&M)) { Status = Pad2KpocFail("media before write", EFI_MEDIA_CHANGED); goto Done; }
  Io->Media->ReadOnly = FALSE;
  Status = Io->WriteBlocks(Io, M.MediaId, Lba, 4096, Block);
  Flush = EFI_ERROR(Status) ? EFI_SUCCESS : Io->FlushBlocks(Io);
  Io->Media->ReadOnly = TRUE;
  if (EFI_ERROR(Status)) { Status = Pad2KpocFail("write flag block", Status); goto Done; }
  if (EFI_ERROR(Flush)) { Status = Pad2KpocFail("flush flag block", Flush); goto Done; }

  SetMem(Check, 4096, 0xA5);
  if (Pad2ProbeReadGpt(&M, Lba, 4096, Check)) { Status = Pad2KpocFail("read back flag block", M.LastReadStatus); goto Done; }
  if (CompareMem(Check, Block, 4096) != 0) Status = Pad2KpocFail("flag block read-back mismatch", EFI_DEVICE_ERROR);

Done:
  if (Io->Media != NULL) Io->Media->ReadOnly = TRUE;
  if (Check != NULL) FreePages(Check, 1);
  if (Block != NULL) FreePages(Block, 1);
  if (W != NULL) FreePages(W, EFI_SIZE_TO_PAGES(sizeof(*W)));
  return Status;
}
#endif

/* SPDX-License-Identifier: GPL-2.0-only */
/* Open-source read-only UEFI UFS storage discovery for OnePlus Pad 2.
 *
 * Uses Pad2UfsHc.h + upstream EDK2 UfsPassThruDxe -> ScsiBusDxe -> ScsiDiskDxe
 * -> DiskIoDxe -> PartitionDxe -> Fat (zero proprietary Qualcomm DXEs).
 *
 * SKU-agnostic discovery:
 *   - Marks every physical and logical BlockIo handle ReadOnly = TRUE
 *     (backed by Pad2UfsHc.h's hardware doorbell write guard).
 *   - Identifies the main data disk (largest 4 KiB physical LUN) and validates
 *     its mirrored primary/backup GPT (Pad2Gpt.h).
 *   - Identifies the reserve LUN containing "oplusreserve1" (for native
 *     allow_kpoc shutdown) via mirrored GPT validation, without hardcoding
 *     per-device GUIDs or SKU capacity.
 *   - Locates the FAT EFI System Partition on the main data disk.
 */
#ifndef PAD2_STORAGE_PROBE_H
#define PAD2_STORAGE_PROBE_H

#include <Protocol/BlockIo.h>
#include <Protocol/PartitionInfo.h>
#include <Protocol/SimpleFileSystem.h>
#include <Library/DevicePathLib.h>

#include "Pad2UfsHc.h"

#define PAD2_EFI_BUILD 1
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "Pad2Gpt.h"
#pragma GCC diagnostic pop

typedef struct {
  EFI_BLOCK_IO_PROTOCOL *Io;
  UINT32                 MediaId;
  UINT64                 Last;
  UINT64                 LastReadLba;
  EFI_STATUS             LastReadStatus;
} PAD2_PROBE_MEDIA;

STATIC EFI_BLOCK_IO_PROTOCOL *mPad2ReserveIo;
STATIC UINT64                 mPad2ReserveLastBlock;
STATIC UINT64                 mPad2ReserveFirst;
STATIC UINT64                 mPad2ReserveLast;
STATIC UINT8                  mPad2ReserveDiskGuid[16];

STATIC BOOLEAN
Pad2ProbeSameMedia (
  IN PAD2_PROBE_MEDIA *M
  )
{
  EFI_BLOCK_IO_MEDIA *B = M->Io->Media;
  return B != NULL && B->ReadOnly && B->MediaPresent && !B->LogicalPartition &&
         B->MediaId == M->MediaId && B->LastBlock == M->Last && B->BlockSize == 4096;
}

STATIC int
Pad2ProbeReadGpt (
  void     *Context,
  uint64_t  Lba,
  size_t    Bytes,
  uint8_t  *Data
  )
{
  PAD2_PROBE_MEDIA *M = Context;
  M->LastReadLba    = Lba;
  M->LastReadStatus = EFI_INVALID_PARAMETER;
  if (!Pad2ProbeSameMedia (M) || Lba > M->Last || (Bytes % 4096) != 0 ||
      Bytes / 4096 > M->Last - Lba + 1 || ((UINTN)Data % 4096) != 0) {
    return -1;
  }
  EFI_STATUS S = M->Io->ReadBlocks (M->Io, M->MediaId, Lba, Bytes, Data);
  M->LastReadStatus = S;
  if (!Pad2ProbeSameMedia (M)) {
    M->LastReadStatus = EFI_MEDIA_CHANGED;
  }
  return EFI_ERROR (M->LastReadStatus);
}

STATIC BOOLEAN
Pad2GptNameEquals (
  IN CONST UINT8  *Entry,
  IN CONST CHAR16 *Name
  )
{
  UINTN I = 0;
  for (; Name[I] != 0 && I < 36; ++I) {
    UINT16 C = (UINT16)(Entry[56 + 2 * I] | (Entry[57 + 2 * I] << 8));
    if (C != Name[I]) {
      return FALSE;
    }
  }
  if (Name[I] != 0) {
    return FALSE;
  }
  for (UINTN B = 56 + 2 * I; B < 128; ++B) {
    if (Entry[B] != 0) {
      return FALSE;
    }
  }
  return TRUE;
}

STATIC BOOLEAN
Pad2DevicePathHasPrefix (
  IN EFI_DEVICE_PATH_PROTOCOL *Child,
  IN EFI_DEVICE_PATH_PROTOCOL *Parent
  )
{
  if (Child == NULL || Parent == NULL) {
    return FALSE;
  }
  UINTN ParentSize = GetDevicePathSize (Parent);
  UINTN ChildSize  = GetDevicePathSize (Child);
  if (ParentSize < sizeof (EFI_DEVICE_PATH_PROTOCOL) || ChildSize < ParentSize) {
    return FALSE;
  }
  UINTN PrefixBytes = ParentSize - sizeof (EFI_DEVICE_PATH_PROTOCOL);
  return CompareMem (Child, Parent, PrefixBytes) == 0;
}

STATIC BOOLEAN
Pad2FsHasFile (
  IN EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs,
  IN CHAR16                          *Path
  )
{
  EFI_FILE_PROTOCOL *Root = NULL, *File = NULL;
  if (EFI_ERROR (Fs->OpenVolume (Fs, &Root)) || Root == NULL) {
    return FALSE;
  }
  EFI_STATUS St = Root->Open (Root, &File, Path, EFI_FILE_MODE_READ, 0);
  if (!EFI_ERROR (St) && File != NULL) {
    File->Close (File);
    Root->Close (Root);
    return TRUE;
  }
  Root->Close (Root);
  return FALSE;
}

STATIC EFI_HANDLE
Pad2StorageProbe (
  VOID
  )
{
  EFI_GUID BlockGuid = EFI_BLOCK_IO_PROTOCOL_GUID;
  EFI_GUID PartGuid  = EFI_PARTITION_INFO_PROTOCOL_GUID;
  EFI_GUID FsGuid    = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
  EFI_GUID EspGuid   = { 0xc12a7328, 0xf81f, 0x11d2, { 0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b } };
  EFI_HANDLE UfsHandle = NULL, *All = NULL;
  EFI_HANDLE MainDiskHandle = NULL, SelectedEsp = NULL;
  UINT64     MainDiskLast = 0;
  UINTN      AllCount = 0, EspMatches = 0, PreferredEspMatches = 0;
  EFI_STATUS Status;
  PAD2_GPT_WORK *Work = NULL;

  mPad2ReserveIo        = NULL;
  mPad2ReserveLastBlock = 0;
  mPad2ReserveFirst     = 0;
  mPad2ReserveLast      = 0;

  Status = gBS->SetWatchdogTimer (0, 0, 0, NULL);
  if (EFI_ERROR (Status)) {
    Pad2Stop (L"Disable probe watchdog", Status);
  }
  Pad2CheckDebugReservations ();

  Status = gBS->LocateHandleBuffer (ByProtocol, &BlockGuid, NULL, &AllCount, &All);
  if (Status != EFI_NOT_FOUND) {
    Pad2Stop (L"Unexpected existing block devices", EFI_ACCESS_DENIED);
  }
  if (All != NULL) {
    FreePool (All);
    All = NULL;
  }

  Pad2Message (L"Starting open-source SM8650 UFS controller (read-only)...\r\n");
  Status = Pad2UfsHcStart (&UfsHandle);
  if (EFI_ERROR (Status)) {
    Pad2Stop (L"Start open-source UFS controller", Status);
  }

  Status = gBS->LocateHandleBuffer (ByProtocol, &BlockGuid, NULL, &AllCount, &All);
  if (EFI_ERROR (Status) || AllCount == 0 || AllCount > 1032) {
    Pad2Stop (L"Enumerate UFS block devices", EFI_ERROR (Status) ? Status : EFI_COMPROMISED_DATA);
  }

  /* Mark EVERY physical and logical BlockIo handle read-only immediately. */
  for (UINTN I = 0; I < AllCount; ++I) {
    EFI_BLOCK_IO_PROTOCOL *Io = NULL;
    Status = gBS->HandleProtocol (All[I], &BlockGuid, (VOID **)&Io);
    if (EFI_ERROR (Status) || Io == NULL || Io->Media == NULL) {
      Pad2Stop (L"UFS block interface", EFI_DEVICE_ERROR);
    }
    Io->Media->ReadOnly = TRUE;
    if (!Io->Media->LogicalPartition && Io->Media->MediaPresent &&
        Io->Media->BlockSize == 4096 && Io->Media->LastBlock > MainDiskLast) {
      MainDiskLast   = Io->Media->LastBlock;
      MainDiskHandle = All[I];
    }
  }
  if (MainDiskHandle == NULL || MainDiskLast < 1024) {
    Pad2Stop (L"Locate main UFS data disk", EFI_NOT_FOUND);
  }

  Work = AllocateAlignedPages (EFI_SIZE_TO_PAGES (sizeof (*Work)), 4096);
  if (Work == NULL) {
    Pad2Stop (L"GPT work buffer", EFI_OUT_OF_RESOURCES);
  }

  /* Validate mirrored GPT on the main data disk and locate oplusreserve1 LUN. */
  for (UINTN I = 0; I < AllCount; ++I) {
    EFI_BLOCK_IO_PROTOCOL *Io = NULL;
    PAD2_PROBE_MEDIA M;
    PAD2_GPT Gpt;
    unsigned Failure = 0;

    if (EFI_ERROR (gBS->HandleProtocol (All[I], &BlockGuid, (VOID **)&Io)) ||
        Io == NULL || Io->Media == NULL || Io->Media->LogicalPartition ||
        !Io->Media->MediaPresent || Io->Media->BlockSize != 4096) {
      continue;
    }

    ZeroMem (&M, sizeof (M));
    M.Io      = Io;
    M.MediaId = Io->Media->MediaId;
    M.Last    = Io->Media->LastBlock;
    PAD2_GPT_IO Reader = { &M, 4096, M.Last, Pad2ProbeReadGpt };

    if (All[I] == MainDiskHandle) {
      if (!Pad2GptReadDetailed (&Reader, Work, &Gpt, &Failure)) {
        FreeAlignedPages (Work, EFI_SIZE_TO_PAGES (sizeof (*Work)));
        FreePool (All);
        Pad2Stop (L"Main disk primary/backup GPT validation", EFI_COMPROMISED_DATA);
      }
      continue;
    }

    /* Non-main physical LUN: check if it holds oplusreserve1 (for native allow_kpoc shutdown). */
    if (!Pad2GptReadDetailed (&Reader, Work, &Gpt, &Failure)) {
      continue;
    }
    for (UINT32 J = 0; J < Gpt.Count; ++J) {
      CONST UINT8 *E = Gpt.Entries + (UINTN)J * Gpt.EntryBytes;
      if (Pad2BsZero (E, 16) || !Pad2GptNameEquals (E, L"oplusreserve1")) {
        continue;
      }
      if (mPad2ReserveIo != NULL) {
        /* Duplicate oplusreserve1: disable native write fail-closed. */
        mPad2ReserveIo = NULL;
        break;
      }
      mPad2ReserveIo        = Io;
      mPad2ReserveLastBlock = M.Last;
      mPad2ReserveFirst     = Pad2Gpt64 (E + 32);
      mPad2ReserveLast      = Pad2Gpt64 (E + 40);
      CopyMem (mPad2ReserveDiskGuid, Gpt.DiskGuid, 16);
    }
  }
  FreeAlignedPages (Work, EFI_SIZE_TO_PAGES (sizeof (*Work)));

  /* Find the FAT EFI System Partition on the main data disk (SKU/UUID-agnostic). */
  EFI_DEVICE_PATH_PROTOCOL *MainDp = DevicePathFromHandle (MainDiskHandle);
  EFI_HANDLE PreferredEsp = NULL;
  for (UINTN I = 0; I < AllCount; ++I) {
    EFI_BLOCK_IO_PROTOCOL           *Io   = NULL;
    EFI_PARTITION_INFO_PROTOCOL     *Part = NULL;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs   = NULL;

    if (EFI_ERROR (gBS->HandleProtocol (All[I], &BlockGuid, (VOID **)&Io)) ||
        Io == NULL || Io->Media == NULL || !Io->Media->LogicalPartition) {
      continue;
    }
    if (!Io->Media->ReadOnly) {
      Pad2Stop (L"Published media not read-only", EFI_ACCESS_DENIED);
    }
    if (!Pad2DevicePathHasPrefix (DevicePathFromHandle (All[I]), MainDp)) {
      continue;
    }
    if (EFI_ERROR (gBS->HandleProtocol (All[I], &PartGuid, (VOID **)&Part)) ||
        Part == NULL || Part->Type != PARTITION_TYPE_GPT) {
      continue;
    }
    if (CompareMem (&Part->Info.Gpt.PartitionTypeGUID, &EspGuid, 16) != 0) {
      continue;
    }
    if (EFI_ERROR (gBS->HandleProtocol (All[I], &FsGuid, (VOID **)&Fs)) || Fs == NULL) {
      continue;
    }

    EspMatches++;
    SelectedEsp = All[I];
    if (Pad2FsHasFile (Fs, L"\\EFI\\PAD2\\BOOT0.BIN") ||
        Pad2FsHasFile (Fs, L"\\EFI\\Linux")) {
      PreferredEspMatches++;
      PreferredEsp = All[I];
    }
  }
  FreePool (All);

  if (PreferredEspMatches == 1) {
    return PreferredEsp;
  }
  if (EspMatches == 1 && SelectedEsp != NULL) {
    return SelectedEsp;
  }
  Pad2Stop (L"Locate Linux ESP on main UFS disk", EFI_NOT_FOUND);
  return NULL;
}

#endif /* PAD2_STORAGE_PROBE_H */

/* SPDX-License-Identifier: GPL-2.0-only */
/* OnePlus Pad 2 (caihong) d20 UEFI boot menu and OS handoff. */
#define PAD2_STOCK_UFS 1
#define PAD2_BOOT_DISK_ONLY 1
#define PAD2_STANDARD_STORAGE_PROBE 1
#define PAD2_LINUX_FILE_BOOT 1
#define PAD2_POWER_ACTIONS 1
#define PAD2_SHUTDOWN_CHANNEL 1
#define PAD2_FIRMWARE_PREFLIGHT 1
#define PAD2_FIRMWARE_SOURCE_PROBE 1
#define PAD2_FIRMWARE_LOAD_PROBE 1
#define PAD2_USB_MENU 1
#define PAD2_USB_HOST 1
#define PAD2_USB_FIRMWARE 1
#define PAD2_USB_CHARGER_ON_DEMAND 1

#include <Library/HobLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Protocol/LoadFile2.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/DevicePath.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DevicePathLib.h>
#include <Library/FdtLib.h>

#include "Pad2Payload.h"
#include "Pad2MenuRender.h"
#include "Pad2MenuPolicy.h"
#include "Pad2Keys.c"

STATIC PAD2_RAM_HEADER *mPad2Header;
STATIC UINT8 *mPad2Base;
STATIC UINT64 mPad2PayloadCapacity;
STATIC UINT64 mPad2ContainerEnd;
STATIC UINT8 *mPad2InitrdData;
STATIC UINTN mPad2InitrdBytes;
STATIC VOID *mAndroidFdt;
STATIC UINT64 mSavedFdtBytes;
STATIC UINT8 *mAndroidInitrd;
STATIC UINTN mAndroidInitrdBytes;
STATIC CHAR16 *mAndroidArgs;
STATIC UINT32 mPad2AndroidReject = 99U; /* 99: check not run */
STATIC CHAR8 mPad2BootMode[24];         /* empty: no oplusboot.mode token */
STATIC CHAR8 mPad2AndroidNotice[96];

/*
 * Quiet until the boot-mode decision: a charger/alarm/crash boot leaves ABL's
 * own screen untouched. Pad2Stop always speaks.
 */
STATIC BOOLEAN mPad2Quiet = TRUE;
STATIC VOID Pad2QuietTrace (UINTN Stage, UINT64 Value) {
  if (!mPad2Quiet) Pad2Trace (Stage, Value);
}
#define Pad2Trace(S,V) Pad2QuietTrace((S),(V))

/*
 * Legacy Linux-assisted power-off fallback flag (retained for non-stock UFS
 * builds; daily d20 writes allow_kpoc natively via Pad2KpocFlag.h).
 */
STATIC BOOLEAN mPad2LinuxPowerOff;
STATIC BOOLEAN mPad2Handoff;        /* "Starting ..." screen is up */
STATIC CHAR8 mPad2StartLabel[64];   /* chosen entry, set by the menu */

STATIC EFI_GUID mPad2FdtGuid = {
  0xb1b621d5, 0xf19c, 0x41a5, {0x83, 0x0b, 0xd9, 0x15, 0x2c, 0x69, 0xaa, 0xe0}
};

STATIC struct {
  VENDOR_DEVICE_PATH Vendor;
  EFI_DEVICE_PATH_PROTOCOL End;
} mPad2InitrdPath = {
  {{MEDIA_DEVICE_PATH, MEDIA_VENDOR_DP, {sizeof(VENDOR_DEVICE_PATH), 0}},
   {0x5568e427, 0x68fc, 0x4f3d, {0xac, 0x74, 0xca, 0x55, 0x52, 0x31, 0xcc, 0x68}}},
  {END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, {sizeof(EFI_DEVICE_PATH_PROTOCOL), 0}}
};

STATIC VOID Pad2DiagnosticScreen (VOID) {
  /*
   * The menu paints the framebuffer directly, outside SimpleTextOut's state.
   * Clear both surfaces before returning ownership to the text console.
   */
  Pad2Rect ((UINT32 *)(UINTN)0xD5100000, 0, 0, PAD2_UI_WIDTH, PAD2_UI_HEIGHT, 0);
  WriteBackDataCacheRange ((VOID *)(UINTN)0xD5100000, PAD2_UI_WIDTH * PAD2_UI_HEIGHT * 4);
  if (gST->ConOut != NULL) {
    gST->ConOut->SetAttribute (gST->ConOut, EFI_TEXT_ATTR (EFI_LIGHTGRAY, EFI_BLACK));
    gST->ConOut->ClearScreen (gST->ConOut);
    gST->ConOut->EnableCursor (gST->ConOut, FALSE);
    gST->ConOut->SetCursorPosition (gST->ConOut, 0, 0);
  }
}

STATIC VOID Pad2Message (CHAR16 *Text) {
  if (mPad2Quiet || mPad2Handoff) return;
  if (gST->ConOut != NULL) gST->ConOut->OutputString (gST->ConOut, Text);
}

STATIC VOID Pad2Stop (CHAR16 *Stage, EFI_STATUS Status) {
  CHAR16 Buffer[192];
  UnicodeSPrint (
    Buffer, sizeof(Buffer),
    L"\r\n%s failed (%r).\r\nRestart the tablet to try again.\r\n",
    Stage, Status
  );
  mPad2Quiet = FALSE;
  if (mPad2Handoff) {
    mPad2Handoff = FALSE;
    if (gST->ConOut != NULL) {
      gST->ConOut->ClearScreen (gST->ConOut);
      gST->ConOut->SetCursorPosition (gST->ConOut, 0, 0);
    }
  }
  Pad2Message (Buffer);
  Pad2Trace (0xEF, Status);
  CpuDeadLoop ();
}

STATIC EFI_STATUS EFIAPI Pad2LoadInitrd (
  EFI_LOAD_FILE2_PROTOCOL *This, EFI_DEVICE_PATH_PROTOCOL *FilePath,
  BOOLEAN BootPolicy, UINTN *BufferSize, VOID *Buffer
) {
  if (This == NULL || FilePath == NULL || BufferSize == NULL) return EFI_INVALID_PARAMETER;
  if (BootPolicy) return EFI_UNSUPPORTED;
  if (!IsDevicePathEnd (FilePath)) return EFI_NOT_FOUND;
  if (Buffer == NULL || *BufferSize < mPad2InitrdBytes) {
    *BufferSize = (UINTN)mPad2InitrdBytes;
    return EFI_BUFFER_TOO_SMALL;
  }
  CopyMem (Buffer, mPad2InitrdData, (UINTN)mPad2InitrdBytes);
  *BufferSize = (UINTN)mPad2InitrdBytes;
  return EFI_SUCCESS;
}

STATIC EFI_LOAD_FILE2_PROTOCOL mPad2Initrd = {Pad2LoadInitrd};

STATIC BOOLEAN Pad2AndroidDataReady (VOID) {
  INT32 Chosen, Len;
  CONST UINT8 *StartProp, *EndProp;
  CONST CHAR8 *Args;
  UINT64 Start, End;
  UINTN I;
  CONST CHAR8 Suffix[] = " efi=noruntime acpi=off";

  mPad2AndroidReject = 0U;
  if (mAndroidFdt != mPad2Base + mPad2Header->SavedFdtOffset ||
      mSavedFdtBytes < 40 || mSavedFdtBytes > mPad2Header->SavedFdtCapacity ||
      FdtCheckHeader (mAndroidFdt) != 0 || FdtTotalSize (mAndroidFdt) != mSavedFdtBytes) {
    mPad2AndroidReject = 1U;
    return FALSE;
  }
  Chosen = FdtPathOffset (mAndroidFdt, "/chosen");
  if (Chosen < 0) {
    mPad2AndroidReject = 2U;
    return FALSE;
  }
  StartProp = FdtGetProp (mAndroidFdt, Chosen, "linux,initrd-start", &Len);
  if (!StartProp || (Len != 4 && Len != 8)) {
    mPad2AndroidReject = 3U;
    return FALSE;
  }
  Start = Pad2Be32 (StartProp);
  if (Len == 8) Start = (Start << 32) | Pad2Be32 (StartProp + 4);
  EndProp = FdtGetProp (mAndroidFdt, Chosen, "linux,initrd-end", &Len);
  if (!EndProp || (Len != 4 && Len != 8)) {
    mPad2AndroidReject = 4U;
    return FALSE;
  }
  End = Pad2Be32 (EndProp);
  if (Len == 8) End = (End << 32) | Pad2Be32 (EndProp + 4);
  if (Start < mPad2ContainerEnd || End <= Start || End > PAD2_WINDOW_END || End - Start > 0x4000000) {
    mPad2AndroidReject = 5U;
    return FALSE;
  }
  Args = FdtGetProp (mAndroidFdt, Chosen, "bootargs", &Len);
  if (!Args || Len < 1 || Len > 8192 || Args[Len - 1] != 0 || AsciiStrLen (Args) != (UINTN)Len - 1) {
    mPad2AndroidReject = 6U;
    return FALSE;
  }
  if (AsciiStrStr (Args, "oplusboot.mode=recovery") || AsciiStrStr (Args, "androidboot.mode=recovery")) {
    mPad2AndroidReject = 7U;
    return FALSE;
  }
  mAndroidArgs = AllocateZeroPool (((UINTN)Len + sizeof(Suffix)) * sizeof(CHAR16));
  if (!mAndroidArgs) {
    mPad2AndroidReject = 8U;
    return FALSE;
  }
  for (I = 0; I < (UINTN)Len - 1; ++I) mAndroidArgs[I] = (UINT8)Args[I];
  for (UINTN J = 0; J < sizeof(Suffix); ++J) mAndroidArgs[I + J] = (UINT8)Suffix[J];
  mAndroidInitrd = (UINT8 *)(UINTN)Start;
  mAndroidInitrdBytes = (UINTN)(End - Start);
  return TRUE;
}

/* Read ABL's oplusboot.mode token from the saved bootloader FDT without writing. */
STATIC VOID Pad2ReadBootMode (VOID) {
  INT32 Chosen, Len;
  CONST CHAR8 *Args, *At;
  UINTN I;

  mPad2BootMode[0] = 0;
  if (mAndroidFdt != mPad2Base + mPad2Header->SavedFdtOffset ||
      mSavedFdtBytes < 40 || mSavedFdtBytes > mPad2Header->SavedFdtCapacity ||
      FdtCheckHeader (mAndroidFdt) != 0 || FdtTotalSize (mAndroidFdt) != mSavedFdtBytes)
    return;
  Chosen = FdtPathOffset (mAndroidFdt, "/chosen");
  if (Chosen < 0) return;
  Args = FdtGetProp (mAndroidFdt, Chosen, "bootargs", &Len);
  if (!Args || Len < 1 || Len > 8192 || Args[Len - 1] != 0 || AsciiStrLen (Args) != (UINTN)Len - 1)
    return;
  for (At = Args; (At = AsciiStrStr (At, "oplusboot.mode=")) != NULL; At += 15) {
    if (At != Args && At[-1] != ' ') continue;
    At += 15;
    for (I = 0; I + 1 < sizeof(mPad2BootMode) && At[I] && At[I] != ' '; ++I)
      mPad2BootMode[I] = At[I];
    mPad2BootMode[I] = 0;
    if (At[I] && At[I] != ' ') {
      mPad2BootMode[0] = '?';
      mPad2BootMode[1] = 0;
    }
    return;
  }
}

/* Restart reason 0x28, left by Linux's caihong-restart hook. */
STATIC BOOLEAN Pad2BootModeLinuxRestart (VOID) {
  return AsciiStrCmp (mPad2BootMode, "modem") == 0;
}

/* The menu is for plain boots only, plus Linux restarts. */
STATIC BOOLEAN Pad2BootModeShowsMenu (VOID) {
  return mPad2BootMode[0] == 0 ||
         AsciiStrCmp (mPad2BootMode, "normal") == 0 ||
         AsciiStrCmp (mPad2BootMode, "reboot") == 0 ||
         Pad2BootModeLinuxRestart ();
}

STATIC VOID Pad2AppendPowerOff (CHAR16 **Command, UINTN *CommandBytes) {
  STATIC CONST CHAR16 Suffix[] = L" quiet systemd.unit=poweroff.target";
  UINTN Chars, Bytes;
  CHAR16 *New;

  if (*Command == NULL || *CommandBytes < sizeof(CHAR16) || (*CommandBytes & 1) ||
      *CommandBytes > 0x10000)
    Pad2Stop (L"Power-off command line", EFI_COMPROMISED_DATA);
  Chars = *CommandBytes / sizeof(CHAR16) - 1;
  if ((*Command)[Chars] != 0)
    Pad2Stop (L"Power-off command terminator", EFI_COMPROMISED_DATA);
  Bytes = Chars * sizeof(CHAR16) + sizeof(Suffix);
  New = AllocatePool (Bytes);
  if (New == NULL)
    Pad2Stop (L"Power-off command line", EFI_OUT_OF_RESOURCES);
  CopyMem (New, *Command, Chars * sizeof(CHAR16));
  CopyMem (New + Chars, Suffix, sizeof(Suffix));
  *Command = New;
  *CommandBytes = Bytes;
}

/* Direct splash-buffer error marker; usable after ExitBootServices. */
STATIC VOID Pad2HandoffBar (UINT32 Color, UINTN Units) {
  UINTN X, Y, W = (Units > 64 ? 64 : Units) * 40;
  if (mPad2Quiet) return;
  for (Y = 40; Y < 120; ++Y) {
    volatile UINT32 *Row = (volatile UINT32 *)(UINTN)(0xD5100000 + Y * 12000);
    for (X = 40; X < 40 + W; ++X) Row[X] = Color;
    WriteBackDataCacheRange ((VOID *)(UINTN)(0xD5100000 + Y * 12000), 12000);
  }
}

VOID EFIAPI Pad2JumpAndroid (UINTN Entry, UINTN Fdt);

STATIC VOID Pad2BootAndroidNative (VOID) {
  CONST UINT64 Target = 0xA8000000ULL;
  UINT8 *Source = mPad2Base + mPad2Header->AndroidOffset;
  UINT64 Bytes = mPad2Header->AndroidSize, Span, Offset, Flags, El;
  UINT64 Fdt = (UINT64)(UINTN)mAndroidFdt, Initrd = (UINT64)(UINTN)mAndroidInitrd;
  EFI_MEMORY_DESCRIPTOR *Map;
  UINTN Capacity = 0, Size, Key, DescriptorSize = 0;
  UINT32 DescriptorVersion;
  EFI_STATUS Status;

  __asm__ volatile ("mrs %0, CurrentEL" : "=r"(El));
  if (El != 4 || Bytes < 64)
    Pad2Stop (L"Native Android entry state", EFI_UNSUPPORTED);
  CopyMem (&Offset, Source + 8, 8);
  CopyMem (&Span, Source + 16, 8);
  CopyMem (&Flags, Source + 24, 8);
  if (*(UINT32 *)(Source + 56) != 0x644D5241 || Offset != 0 || (Flags & 1) ||
      Span < Bytes || Span > 0x4000000 || (UINT64)(UINTN)Source < Target + Span ||
      Fdt < Target + Span || mSavedFdtBytes > 0x200000 || Fdt > PAD2_WINDOW_END - mSavedFdtBytes ||
      Initrd < Target + Span || mAndroidInitrdBytes > 0x4000000 || Initrd > PAD2_WINDOW_END - mAndroidInitrdBytes)
    Pad2Stop (L"Native Android memory layout", EFI_COMPROMISED_DATA);
  Status = gBS->GetMemoryMap (&Capacity, NULL, &Key, &DescriptorSize, &DescriptorVersion);
  if (Status != EFI_BUFFER_TOO_SMALL || !DescriptorSize || Capacity > 0x100000 || DescriptorSize > 1024)
    Pad2Stop (L"Native Android memory map size", Status);
  Capacity += 32 * DescriptorSize;
  Map = AllocatePool (Capacity);
  if (Map == NULL)
    Pad2Stop (L"Native Android memory map allocation", EFI_OUT_OF_RESOURCES);
  if (mPad2Quiet) {
    ZeroMem ((VOID *)(UINTN)0xD5100000, 3000 * 2120 * 4);
    WriteBackDataCacheRange ((VOID *)(UINTN)0xD5100000, 3000 * 2120 * 4);
  }
  Pad2Message (L"Starting Android.\r\n");
  /*
   * All payload-header values needed below were captured before this copy.
   * The destination overwrites the disposable menu container, never firmware.
   */
  CopyMem ((VOID *)(UINTN)Target, Source, (UINTN)Bytes);
  ZeroMem ((VOID *)(UINTN)(Target + Bytes), (UINTN)(Span - Bytes));
  if (CompareMem ((VOID *)(UINTN)Target, Source, (UINTN)Bytes) != 0)
    Pad2Stop (L"Native Android kernel copy", EFI_COMPROMISED_DATA);
  WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)Target, (UINTN)Span);
  WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)Fdt, (UINTN)mSavedFdtBytes);
  WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)Initrd, mAndroidInitrdBytes);
  Pad2Trace (0xB5, Target);
  /* No console, allocation or other boot-service calls after the first exit attempt. */
  for (UINTN Attempt = 0; Attempt < 64; ++Attempt) {
    Size = Capacity;
    Status = gBS->GetMemoryMap (&Size, Map, &Key, &DescriptorSize, &DescriptorVersion);
    if (EFI_ERROR (Status)) {
      Pad2HandoffBar (0x00FF00FF, 64);
      CpuDeadLoop ();
    }
    Status = gBS->ExitBootServices (gImageHandle, Key);
    if (!EFI_ERROR (Status)) {
      Pad2Trace (0xB7, Target);
      Pad2JumpAndroid ((UINTN)Target, (UINTN)Fdt);
      CpuDeadLoop ();
    }
    if (Status != EFI_INVALID_PARAMETER) {
      Pad2HandoffBar (0x00FFFF00, 64);
      CpuDeadLoop ();
    }
  }
  Pad2HandoffBar (0x00FF0000, 64);
  CpuDeadLoop ();
}

/* Refuse OS handoff unless high-DDR debug areas are excluded from EFI allocation. */
STATIC VOID Pad2CheckDebugReservations (VOID) {
  EFI_MEMORY_DESCRIPTOR *Map = NULL;
  UINTN Bytes = 0, Key = 0, Stride = 0;
  UINT32 Version = 0;
  EFI_STATUS Status;
  CONST UINT64 Starts[2] = {0xAFE5C0000ULL, 0xAFE800000ULL};
  CONST UINT64 Ends[2] = {0xAFE800000ULL, 0xB00000000ULL};

  Status = gBS->GetMemoryMap (&Bytes, NULL, &Key, &Stride, &Version);
  if (Status != EFI_BUFFER_TOO_SMALL || Stride < sizeof(EFI_MEMORY_DESCRIPTOR) || Bytes > 0x100000)
    Pad2Stop (L"Reservation map size", EFI_COMPROMISED_DATA);
  Bytes += 16 * Stride;
  Map = AllocatePool (Bytes);
  if (!Map)
    Pad2Stop (L"Reservation map allocation", EFI_OUT_OF_RESOURCES);
  Status = gBS->GetMemoryMap (&Bytes, Map, &Key, &Stride, &Version);
  if (EFI_ERROR (Status))
    Pad2Stop (L"Reservation map", Status);
  for (UINTN Region = 0; Region < 2; ++Region) {
    UINT64 Cursor = Starts[Region];
    while (Cursor < Ends[Region]) {
      UINT64 Next = Cursor;
      for (UINTN Offset = 0; Offset + Stride <= Bytes; Offset += Stride) {
        EFI_MEMORY_DESCRIPTOR *D = (VOID *)((UINT8 *)Map + Offset);
        UINT64 End = D->PhysicalStart + EFI_PAGES_TO_SIZE (D->NumberOfPages);
        if (D->PhysicalStart <= Cursor && End > Cursor && D->Type == EfiReservedMemoryType)
          Next = End < Ends[Region] ? End : Ends[Region];
      }
      if (Next == Cursor)
        Pad2Stop (L"High DDR reservation missing", EFI_COMPROMISED_DATA);
      Cursor = Next;
    }
  }
  FreePool (Map);
}

#include "Pad2StorageProbe.h"
#include "Pad2ExternalLinuxFiles.h"
#include "Pad2KpocFlag.h"
#include "Pad2ManagedMenu.h"

STATIC VOID Pad2BootMenu (VOID) {
  EFI_STATUS Status;
  EFI_HANDLE InitrdHandle = NULL, Child = NULL;
  EFI_DEVICE_PATH_PROTOCOL *KernelPath = NULL;
  EFI_LOADED_IMAGE_PROTOCOL *Loaded;
  UINTN HandlesCount = 0;
  EFI_HANDLE *Handles = NULL;
  EFI_GUID BlockIoGuid = {
    0x964e5b21, 0x6459, 0x11d2, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
  };
  CHAR16 Buffer[192];
  VOID *Dtb = NULL;
  UINTN KernelBytes = 0, CommandBytes = 0;
  CHAR16 *Command = NULL;
  BOOLEAN AndroidReady;
  INTN Choice;

  {
    CONST EFI_GUID HandoffGuid = {
      0x639ed802, 0xc120, 0x4af7, {0xb1, 0xfa, 0x1a, 0x8c, 0x83, 0xdc, 0xf6, 0x52}
    };
    VOID *Hob = GetFirstGuidHob (&HandoffGuid);
    UINT64 Base, Span;
    if (Hob == NULL || GET_GUID_HOB_DATA_SIZE (Hob) != 32)
      Pad2Stop (L"Missing boot address HOB", EFI_COMPROMISED_DATA);
    CopyMem (&Base, GET_GUID_HOB_DATA (Hob), 8);
    CopyMem (&Span, (UINT8 *)GET_GUID_HOB_DATA (Hob) + 8, 8);
    CopyMem (&mAndroidFdt, (UINT8 *)GET_GUID_HOB_DATA (Hob) + 16, 8);
    CopyMem (&mSavedFdtBytes, (UINT8 *)GET_GUID_HOB_DATA (Hob) + 24, 8);
    mPad2ContainerEnd = Base + Span;
    if (!Pad2ContainerValid (Base, Span))
      Pad2Stop (L"Boot container bounds", EFI_COMPROMISED_DATA);
    if (*(UINT32 *)(UINTN)(Base + 56) != 0x644D5241 || *(UINT64 *)(UINTN)(Base + 16) != Span)
      Pad2Stop (L"Boot container identity", EFI_COMPROMISED_DATA);
    mPad2Base = (UINT8 *)(UINTN)(Base + 0x800000);
    mPad2PayloadCapacity = Span - 0x800000;
    Pad2Trace (0xA0, (UINTN)mPad2Base);
  }

  mPad2Header = (PAD2_RAM_HEADER *)mPad2Base;
  Status = gBS->LocateHandleBuffer (ByProtocol, &BlockIoGuid, NULL, &HandlesCount, &Handles);
  if (Status != EFI_NOT_FOUND)
    Pad2Stop (L"Block device or unexpected lookup status", EFI_ACCESS_DENIED);
  if (Handles != NULL) FreePool (Handles);
  if (!Pad2PayloadValid (mPad2Header, mPad2PayloadCapacity) ||
      mPad2Header->Magic[7] != '3')
    Pad2Stop (L"RAM menu payload bounds", EFI_COMPROMISED_DATA);
  Pad2Trace (0xA1, mPad2Header->TotalSize);
  Status = gBS->SetWatchdogTimer (0, 0, 0, NULL);
  if (EFI_ERROR (Status)) Pad2Stop (L"Disable EFI watchdog", Status);
  Pad2CheckDebugReservations ();
  AndroidReady = Pad2AndroidDataReady ();
  Pad2ReadBootMode ();
  if (mPad2AndroidReject == 7U)
    AsciiSPrint (
      mPad2AndroidNotice, sizeof(mPad2AndroidNotice),
      "Recovery/fastbootd requested: can't start here. Choose Linux."
    );
  else
    AsciiSPrint (
      mPad2AndroidNotice, sizeof(mPad2AndroidNotice),
      "Android data unavailable (check %u, mode %a).",
      mPad2AndroidReject, mPad2BootMode[0] ? mPad2BootMode : "none"
    );
  if (AndroidReady && !Pad2BootModeShowsMenu ())
    Pad2BootAndroidNative (); /* Quiet; does not return. */

  mPad2Quiet = FALSE;
  Pad2Message (L"\r\nOnePlus Pad 2: UEFI boot menu\r\n");
  EFI_HANDLE Esp = Pad2StorageProbe ();
#ifdef PAD2_USB_HOST
  mPad2UsbInternalReady = TRUE;
#endif
  Pad2ImportEntries (Esp);
  Choice = Pad2ChooseManaged (AndroidReady);

  if (gST->ConOut != NULL) {
    UINTN Columns, Rows;
    gST->ConOut->ClearScreen (gST->ConOut);
    Status = gST->ConOut->QueryMode (gST->ConOut, gST->ConOut->Mode->Mode, &Columns, &Rows);
    if (EFI_ERROR (Status) || Rows == 0)
      Pad2Stop (L"Boot message layout", EFI_UNSUPPORTED);
    gST->ConOut->EnableCursor (gST->ConOut, FALSE);
    Status = gST->ConOut->SetCursorPosition (gST->ConOut, 0, 0);
    if (EFI_ERROR (Status))
      Pad2Stop (L"Boot message position", Status);
  }
  {
    CHAR8 Line[80];
    CONST CHAR8 *Name = mPad2StartLabel[0] ? mPad2StartLabel : (Choice == 1 ? "Android" : "Linux");
    if (mPad2LinuxPowerOff) {
      AsciiStrCpyS (Line, sizeof(Line), "Shutting down");
      mPad2StartKind = Pad2KindPower;
    } else {
      AsciiSPrint (Line, sizeof(Line), "Starting %a", Name);
    }
    Pad2ShelfStarting (Line);
    mPad2Handoff = TRUE;
  }

  if (Choice == 1)
    Pad2BootAndroidNative (); /* Does not return. */

  mPad2InitrdData = NULL;
  mPad2InitrdBytes = 0;
  Pad2PrepareExternalLinuxFiles (Esp, &Dtb, &Command, &KernelBytes, &CommandBytes);
  if (mPad2LinuxPowerOff)
    Pad2AppendPowerOff (&Command, &CommandBytes);
#ifdef PAD2_USB_PMIC_EVENTS_RVA
  Pad2UsbLogAppend (&Command, &CommandBytes);
#endif
  KernelPath = FileDevicePath (Esp, mPad2LinuxKernelName);
  if (KernelPath == NULL)
    Pad2Stop (L"Linux kernel device path", EFI_OUT_OF_RESOURCES);

  Status = gBS->InstallConfigurationTable (&mPad2FdtGuid, Dtb);
  if (EFI_ERROR (Status)) Pad2Stop (L"Device tree", Status);
  Status = gBS->InstallProtocolInterface (
    &InitrdHandle, &gEfiDevicePathProtocolGuid, EFI_NATIVE_INTERFACE, &mPad2InitrdPath
  );
  if (EFI_ERROR (Status)) Pad2Stop (L"Initrd device path", Status);
  Status = gBS->InstallProtocolInterface (
    &InitrdHandle, &gEfiLoadFile2ProtocolGuid, EFI_NATIVE_INTERFACE, &mPad2Initrd
  );
  if (EFI_ERROR (Status)) Pad2Stop (L"Initrd LoadFile2", Status);

  UnicodeSPrint (Buffer, sizeof(Buffer), L"Loading %lu-byte selected EFI kernel.\r\n", KernelBytes);
  Pad2Message (Buffer);
  Pad2Trace (0xA2, KernelBytes);
  Status = gBS->LoadImage (FALSE, gImageHandle, KernelPath, NULL, 0, &Child);
  Pad2Trace (0xA3, Status);
  if (EFI_ERROR (Status)) Pad2Stop (L"LoadImage(kernel)", Status);
  Status = gBS->HandleProtocol (Child, &gEfiLoadedImageProtocolGuid, (VOID **)&Loaded);
  if (EFI_ERROR (Status)) Pad2Stop (L"Loaded image protocol", Status);
  Loaded->LoadOptions = Command;
  Loaded->LoadOptionsSize = (UINT32)CommandBytes;
  Pad2Message (L"Starting the selected EFI kernel with RAM initrd.\r\n");
  Pad2Trace (0xA4, Loaded->ImageBase == NULL ? 0 : (UINTN)Loaded->ImageBase);
  Status = gBS->StartImage (Child, NULL, NULL);
  Pad2Stop (L"Kernel returned to UEFI", Status);
}

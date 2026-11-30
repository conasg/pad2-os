/**
  Copyright (c) 2011-2017, ARM Limited. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Library/PcdLib.h>
#include <Library/DebugLib.h>
#include <Library/PrePiLib.h>
#include <Library/DebugAgentLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/SerialPortLib.h>
#include <Library/PlatformSecLib.h>
#include <Library/PrePiHobListPointerLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/TimerLib.h>
#include <Library/HobLib.h>

#include "Sec.h"
UINT64 gPad2BootBase = MAX_UINT64;
UINT64 gPad2BootSpan = MAX_UINT64;
UINT64 gPad2AblFdt = MAX_UINT64;
STATIC UINT64 mPad2SavedFdt = 0;
STATIC UINT64 mPad2SavedFdtBytes = 0;
#include "Pad2Payload.h"
STATIC VOID Pad2PreserveAblFdt(VOID) {
  PAD2_RAM_HEADER *H;
  UINT64 Base=gPad2BootBase, Span=gPad2BootSpan, Source=gPad2AblFdt, Dest;
  UINT32 Bytes;
  mPad2SavedFdt=0; mPad2SavedFdtBytes=0;
  if(!Pad2ContainerValid(Base,Span)) return;
  H=(PAD2_RAM_HEADER *)(UINTN)(Base+PAD2_PAYLOAD_OFFSET);
  if(!Pad2PayloadValid(H,Span-PAD2_PAYLOAD_OFFSET)) return;
  // ABL's FDT may be in the future DXE heap: preserve it before heap setup.
  if(Source<Base+Span || Source>0xD3A00000ULL-40 || (Source & 7)) return;
  if(Pad2Be32((UINT8 *)(UINTN)Source)!=0xD00DFEED) return;
  Bytes=Pad2Be32((UINT8 *)(UINTN)Source+4);
  if(Bytes<40 || Bytes>H->SavedFdtCapacity || Bytes>0xD3A00000ULL-Source) return;
  Dest=Base+PAD2_PAYLOAD_OFFSET+H->SavedFdtOffset;
  CopyMem((VOID *)(UINTN)Dest,(VOID *)(UINTN)Source,Bytes);
  WriteBackDataCacheRange((VOID *)(UINTN)Dest,Bytes);
  mPad2SavedFdt=Dest; mPad2SavedFdtBytes=Bytes;
}
#include "Pad2DxeTrace.h"
#include "Pad2Markers.h"

#ifndef MDEPKG_NDEBUG
STATIC
VOID
ClearFrameBuffer (VOID)
{
  EFI_MEMORY_REGION_DESCRIPTOR FrameBufferRegion;

  // Locate "Display Reserved" Memory Region
  LocateMemoryRegionByName ("Display Reserved", &FrameBufferRegion);
  LocateMemoryRegionByName ("Display_Reserved", &FrameBufferRegion);

  // Clear Memory Region
  if (FrameBufferRegion.Address != 0 && FrameBufferRegion.Length != 0) {
    ZeroMem ((VOID *)FrameBufferRegion.Address, FrameBufferRegion.Length);
  }
}

STATIC
VOID
PrintFirmwareVersion (VOID)
{
  // Clear Frame Buffer
  ClearFrameBuffer ();

  // Print UEFI Version Message
  DEBUG ((EFI_D_WARN, "\n"));
  DEBUG ((EFI_D_WARN, "Project Silicium for %a %a\n",            FixedPcdGetPtr (PcdSmbiosSystemManufacturer), FixedPcdGetPtr (PcdSmbiosSystemModel)));
  DEBUG ((EFI_D_WARN, "Firmware Version %s Build at %a on %a\n", PcdGetPtr (PcdFirmwareVersionString), __TIME__, __DATE__));
  DEBUG ((EFI_D_WARN, "\n"));
}
#endif

STATIC
EFI_STATUS
InitializeMemory (VOID)
{
  EFI_STATUS                    Status;
  EFI_MEMORY_REGION_DESCRIPTOR  UefiMemoryRegion;
  EFI_HOB_HANDOFF_INFO_TABLE   *HobList;

  // Locate "DXE Heap" Memory Region
  LocateMemoryRegionByName ("DXE Heap", &UefiMemoryRegion);
  LocateMemoryRegionByName ("DXE_Heap", &UefiMemoryRegion);

  // Save UEFI Memory Details
  UINTN UefiMemoryBase = UefiMemoryRegion.Address;
  UINTN UefiMemorySize = UefiMemoryRegion.Length;

  // Verify UEFI Memory Base
  if (UefiMemoryBase == 0 && UefiMemorySize == 0) {
    DEBUG ((EFI_D_ERROR, "Failed to Locate \"DXE Heap\" Memory Region!\n"));
    return EFI_NOT_FOUND;
  }

  // Initialize HOB List
  HobList = HobConstructor ((VOID *)UefiMemoryBase, UefiMemorySize, (VOID *)UefiMemoryBase, (VOID *)(UefiMemoryBase + UefiMemorySize));
  PrePeiSetHobList (HobList);

  // Initialize MMU & Memory HOBs
  Status = MemoryPeim (UefiMemoryBase, UefiMemorySize);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  // Build Stack HOB
  BuildStackHob (FixedPcdGet64 (PcdCPUCoresStackBase), FixedPcdGet32 (PcdCPUCorePrimaryStackSize));

  return EFI_SUCCESS;
}

STATIC
VOID
SecMain (VOID)
{
  EFI_STATUS Status;

  // Do Platform Specific Initialization
  PlatformInitialize ();
  Pad2Mark (4); // platform assembly and SMMU initialization returned

#ifndef MDEPKG_NDEBUG
  // Initialize Serial Port
  Status = SerialPortInitialize ();
  if (EFI_ERROR (Status)) {
    return;
  }

  // Print Firmware Version
  PrintFirmwareVersion ();

  // Initialize Debug Agent
  InitializeDebugAgent (DEBUG_AGENT_INIT_POSTMEM_SEC, NULL, NULL);
  SaveAndSetDebugTimerInterrupt (TRUE);
#endif

  // Initialize Memory
  Status = InitializeMemory ();
  if (EFI_ERROR (Status)) {
    return;
  }

  Pad2Mark (5); // memory/MMU initialization returned
  {
    CONST EFI_GUID HandoffGuid = {0x639ed802,0xc120,0x4af7,{0xb1,0xfa,0x1a,0x8c,0x83,0xdc,0xf6,0x52}};
    UINT64 Handoff[4] = {gPad2BootBase, gPad2BootSpan, mPad2SavedFdt, mPad2SavedFdtBytes};
    if (BuildGuidDataHob (&HandoffGuid, Handoff, sizeof (Handoff)) == NULL) {
      Pad2Trace (0xE0, 0);
      CpuDeadLoop ();
    }
  }


  // Build CPU HOB
  BuildCpuHob (ArmGetPhysicalAddressBits (), PcdGet8 (PcdPrePiCpuIoSize));

  // Set the Boot Mode
  SetBootMode (BOOT_WITH_DEFAULT_SETTINGS);

  // Initialize Platform HOBs
  Status = PlatformPeim ();
  if (EFI_ERROR (Status)) {
    return;
  }

  // Run Library Cconstructors
  ProcessLibraryConstructorList ();

  // Decompress all FVs
  Status = DecompressFirstFv ();
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "Failed to Decompress FV! Status = %r\n", Status));
    return;
  }

  Pad2Mark (6); // FV decompression returned successfully

  // Load DXE Core
  Pad2Trace (0x10, 0);
  Status = LoadDxeCoreFromFv (NULL, 0);
  Pad2Trace (0x1F, Status);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "Failed to Load DXE Core! Status = %r\n", Status));
  }
}

VOID
SecEntry (VOID)
{
  Pad2Mark (3); // SEC C entry, before cache setup

  // Disable Data Cache
  ArmDisableDataCache ();

  // Invalidate Instruction Cache
  ArmInvalidateInstructionCache ();

  // Enable Instruction Cache
  ArmEnableInstructionCache ();

  // Invalidate Stack & UEFI FD D-Cache
  InvalidateDataCacheRange ((VOID *)FixedPcdGet64 (PcdCPUCoresStackBase), FixedPcdGet32 (PcdCPUCorePrimaryStackSize));
  InvalidateDataCacheRange ((VOID *)FixedPcdGet64 (PcdFdBaseAddress),     FixedPcdGet32 (PcdFdSize));

  // Verify Exception Vector Table
  ASSERT (((UINTN)SecVectorTable & ARM_VECTOR_TABLE_ALIGNMENT) == 0);

  // Enable new Exception Vector Table
  ArmWriteVBar ((UINTN)SecVectorTable);

  Pad2PreserveAblFdt ();

  // Enter Main SEC Function
  SecMain ();
}

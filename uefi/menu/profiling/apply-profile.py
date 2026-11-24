#!/usr/bin/env python3
"""Apply timing-only changes to a disposable copy of the exact retained v10 tree.
No device access. Refuses mismatched/already-modified sources before any writes.
"""
import argparse
import hashlib
from pathlib import Path
import shutil

PINS = {
 'BootShim/BootShim.S': '9902facf4eacdf59eae604568f623a741c227b5bdd92229b50ff162d6bb70473',
 'Mu_Basecore/MdeModulePkg/Core/Dxe/Dispatcher/Dispatcher.c': '1b8f9d94269fad9e2e5d2e6c50b577f5b89cfdb3a34941c1fed51050cac03c99',
 'Silicon/Silicium/SiliciumPkg/Sec/Sec.c': 'c4c94b14eb09895edc70dec5d11c3e9496a36264b98700caf47cf68555f1b615',
 'Silicon/Silicium/SiliciumPkg/Sec/AArch64/ModuleEntryPoint.S': '5a983315de4c8faf6da989875c4f62b18057661221ec269926b148539b1f4a37',
 'Silicon/Silicium/SiliciumPkg/Library/BootManagerLib/Pad2RamBoot.c': '22656484059d0e6ba51aea1845ba0371e313de0c7fd7553490ba68b81095d0b2',
}


def once(text, old, new):
    if text.count(old) != 1:
        raise ValueError('expected one source anchor: ' + repr(old))
    return text.replace(old, new)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, required=True)
    args = parser.parse_args()
    root = args.root.resolve()
    source = {}
    for name, expected in PINS.items():
        data = (root / name).read_bytes()
        if hashlib.sha256(data).hexdigest() != expected:
            raise ValueError('source is not exact v10: ' + name)
        source[name] = data.decode()
    name = 'BootShim/BootShim.S'
    source[name] = once(source[name], '_Start:\n',
                       '_Start:\n  isb\n  mrs x16, cntvct_el0\n')
    source[name] = once(source[name], '  br    x5\n',
                       '  mov   x3, x16  /* Timing handoff, preserved across copy/markers. */\n  br    x5\n')
    name = 'Silicon/Silicium/SiliciumPkg/Sec/AArch64/ModuleEntryPoint.S'
    source[name] = once(source[name], '  // Do Platform Specific Initialization', '''  // Capture entry before platform initialization; x3 is the BootShim timestamp.
  ldr   x9, =ASM_PFX (gPad2ShimTicks)
  str   x3, [x9]
  dc    cvac, x9
  isb
  mrs   x10, cntvct_el0
  ldr   x9, =ASM_PFX (gPad2SecTicks)
  str   x10, [x9]
  dc    cvac, x9
  dsb   sy

  // Do Platform Specific Initialization''')
    name = 'Silicon/Silicium/SiliciumPkg/Sec/Sec.c'
    source[name] = once(source[name], 'UINT64 gPad2BootBase = MAX_UINT64;',
                       '#include "Pad2BootProfile.h"\nUINT64 gPad2ShimTicks = MAX_UINT64;\nUINT64 gPad2SecTicks = MAX_UINT64;\nUINT64 gPad2BootBase = MAX_UINT64;')
    source[name] = once(source[name], '  // Build CPU HOB', '''  {
    CONST EFI_GUID TimingGuid = PAD2_PROFILE_HOB_GUID;
    UINT64 Timing[4] = {1, Pad2ProfileFrequency(), gPad2ShimTicks, gPad2SecTicks};
    if (BuildGuidDataHob(&TimingGuid, Timing, sizeof(Timing)) == NULL) {
      Pad2Trace(0xE1, 0);
      CpuDeadLoop();
    }
  }

  // Build CPU HOB''')
    name = 'Mu_Basecore/MdeModulePkg/Core/Dxe/Dispatcher/Dispatcher.c'
    source[name] = once(source[name], '#include "Pad2DxeTrace.h"',
                       '#include "Pad2DxeTrace.h"\n#include "Pad2ProfileDispatcher.h"')
    source[name] = once(source[name], '  gDispatcherRunning = TRUE;', '''  Status = Pad2ProfileInitialize();
  if (EFI_ERROR(Status)) {
    Pad2Trace(0xE2, Status);
    CpuDeadLoop();
  }
  gDispatcherRunning = TRUE;''')
    if source[name].count('Pad2TraceDriver (') != 6:
        raise ValueError('unexpected dispatcher trace sites')
    source[name] = source[name].replace('Pad2TraceDriver (', 'Pad2ProfileTrace (')
    name = 'Silicon/Silicium/SiliciumPkg/Library/BootManagerLib/Pad2RamBoot.c'
    source[name] = once(source[name], 'STATIC BOOLEAN Pad2AndroidDataReady',
                       '#include "Pad2ProfileMenu.h"\n\nSTATIC BOOLEAN Pad2AndroidDataReady')
    source[name] = once(source[name], '  if(!ChKeysStart(&Keys)) {',
                       '  Pad2ProfileMenuVisible();\n  if(!ChKeysStart(&Keys)) {')
    source[name] = once(source[name], '  for(;;) {\n    int Valid=ChKeysSample',
                       '  Pad2ProfileMenuReady();\n  for(;;) {\n    int Valid=ChKeysSample')
    source[name] = once(source[name], '  INTN Choice;\n',
                       '  INTN Choice;\n  Pad2ProfileMenuEntry();\n')
    source[name] = once(source[name], '  Status = gBS->InstallConfigurationTable(&mPad2FdtGuid, Dtb);',
                       '  Pad2ProfileExport(Dtb); // Linux path only; native Android never returns here.\n  Status = gBS->InstallConfigurationTable(&mPad2FdtGuid, Dtb);')
    additions = {
        'Silicon/Silicium/SiliciumPkg/Sec': ['Pad2BootProfile.h'],
        'Mu_Basecore/MdeModulePkg/Core/Dxe/Dispatcher': ['Pad2BootProfile.h', 'Pad2ProfileDispatcher.h'],
        'Silicon/Silicium/SiliciumPkg/Library/BootManagerLib': ['Pad2BootProfile.h', 'Pad2ProfileMenu.h'],
    }
    here = Path(__file__).resolve().parent
    for directory, names in additions.items():
        for name in names:
            if (root / directory / name).exists():
                raise ValueError('refusing to overwrite existing timing header: ' + name)
            (here / name).read_bytes()
    for name, data in source.items():
        (root / name).write_text(data)
    for directory, names in additions.items():
        for name in names:
            shutil.copyfile(here / name, root / directory / name)
    print('Applied timing-only source changes; native wrapper and OS payloads untouched.')


if __name__ == '__main__':
    main()

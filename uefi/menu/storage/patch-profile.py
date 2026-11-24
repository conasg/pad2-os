#!/usr/bin/env python3
"""Timing build (--boot-profile): where the time goes before the menu appears.

The v10 timing build (profiling/apply-profile.py) on top of today's daily menu,
applied after patch-boot-mode.py:
- BootShim keeps its entry counter in x16 (the FD copy loop uses x2/x3) and passes
  it to SEC in x3; SEC stores it with its own entry counter in a GUID HOB.
- The DXE dispatcher times every driver load/start (profiling/Pad2ProfileDispatcher.h).
- The menu adds its own steps (storage start, saved entries, Linux files) and the first
  paint (storage/Pad2ProfileBds.h), and on a Linux boot copies the report into the
  Linux DTB at /chosen/caihong,uefi-profile-v1. profiling/read-profile.py decodes it.
Nothing stops the boot if the report can't be made. Diagnostic RAM builds only.
"""
from pathlib import Path
import shutil


def once(text, old, new):
    assert text.count(old) == 1, old
    return text.replace(old, new)


lib = Path('Silicon/Silicium/SiliciumPkg/Library/BootManagerLib')
shim = Path('BootShim/BootShim.S')
t = shim.read_text()
t = once(t, '_Start:\n', '_Start:\n  isb\n  mrs x16, cntvct_el0  /* Pad2 timing: shim entry */\n')
t = once(t, '  br    x5\n', '  mov   x3, x16  /* Pad2 timing handoff to SEC */\n  br    x5\n')
shim.write_text(t)

p = Path('Silicon/Silicium/SiliciumPkg/Sec/AArch64/ModuleEntryPoint.S')
t = p.read_text()
t = once(t, '  // Do Platform Specific Initialization', '''  // Capture entry before platform initialization; x3 is the BootShim timestamp.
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
p.write_text(t)

p = Path('Silicon/Silicium/SiliciumPkg/Sec/Sec.c')
t = p.read_text()
t = once(t, 'UINT64 gPad2BootBase = MAX_UINT64;',
         '#include "Pad2BootProfile.h"\nUINT64 gPad2ShimTicks = MAX_UINT64;\nUINT64 gPad2SecTicks = MAX_UINT64;\nUINT64 gPad2BootBase = MAX_UINT64;')
t = once(t, '  // Build CPU HOB', '''  {
    CONST EFI_GUID TimingGuid = PAD2_PROFILE_HOB_GUID;
    UINT64 Timing[4] = {1, Pad2ProfileFrequency(), gPad2ShimTicks, gPad2SecTicks};
    BuildGuidDataHob(&TimingGuid, Timing, sizeof(Timing)); /* no HOB: no report */
  }

  // Build CPU HOB''')
p.write_text(t)

p = Path('Mu_Basecore/MdeModulePkg/Core/Dxe/Dispatcher/Dispatcher.c')
t = p.read_text()
t = once(t, '#include "Pad2DxeTrace.h"', '#include "Pad2DxeTrace.h"\n#include "Pad2ProfileDispatcher.h"')
t = once(t, '  gDispatcherRunning = TRUE;', '  Pad2ProfileInitialize(); /* failure only means no report */\n  gDispatcherRunning = TRUE;')
assert t.count('Pad2TraceDriver (') == 6
p.write_text(t.replace('Pad2TraceDriver (', 'Pad2ProfileTrace ('))

p = lib / 'Pad2RamBoot.c'
t = p.read_text()
t = once(t, 'STATIC BOOLEAN Pad2AndroidDataReady', '#include "Pad2ProfileBds.h"\n\nSTATIC BOOLEAN Pad2AndroidDataReady')
t = once(t, '  INTN Choice;\n', '  INTN Choice;\n  UINT32 Pad2Step;\n  Pad2ProfileMenuEntry();\n')
t = once(t, '  EFI_HANDLE Esp=Pad2StorageProbe();\n',
         '  Pad2Step=Pad2ProfileStep(PAD2_PROFILE_PHASE_STORAGE);\n  EFI_HANDLE Esp=Pad2StorageProbe();\n  Pad2ProfileStepDone(Pad2Step);\n')
t = once(t, '  Pad2ImportEntries(Esp);\n',
         '  Pad2Step=Pad2ProfileStep(PAD2_PROFILE_PHASE_ENTRIES);\n  Pad2ImportEntries(Esp);\n  Pad2ProfileStepDone(Pad2Step);\n')
t = once(t, '    Pad2PrepareExternalLinuxFiles(Esp,&Dtb,&Command,&KernelBytes,&CommandBytes);\n',
         '    Pad2Step=Pad2ProfileStep(PAD2_PROFILE_PHASE_LINUX);\n'
         '    Pad2PrepareExternalLinuxFiles(Esp,&Dtb,&Command,&KernelBytes,&CommandBytes);\n'
         '    Pad2ProfileStepDone(Pad2Step);\n')
t = once(t, '  Status = gBS->InstallConfigurationTable(&mPad2FdtGuid, Dtb);',
         '  if (Choice == 0) Pad2ProfileExport(Dtb); // Linux only; Android never returns here.\n'
         '  Status = gBS->InstallConfigurationTable(&mPad2FdtGuid, Dtb);')
p.write_text(t)
shutil.copy2(p, '/out/built-Pad2RamBoot.c')

m = lib / 'Pad2ManagedMenu.h'
t = m.read_text()
t = once(t, '      Pad2ManagedPaint(State.Selected,Count,Seconds>0?Message:Notice);\n',
         '      Pad2ManagedPaint(State.Selected,Count,Seconds>0?Message:Notice);\n      Pad2ProfileMenuVisible();\n')
m.write_text(t)
shutil.copy2(m, '/out/built-Pad2ManagedMenu.h')

for directory, names in {
    'Silicon/Silicium/SiliciumPkg/Sec': ['Pad2BootProfile.h'],
    'Mu_Basecore/MdeModulePkg/Core/Dxe/Dispatcher': ['Pad2BootProfile.h', 'Pad2ProfileDispatcher.h'],
    str(lib): ['Pad2BootProfile.h', 'Pad2ProfileBds.h'],
}.items():
    for name in names:
        shutil.copy2('/storage/' + name, Path(directory) / name)
print('boot profile applied')

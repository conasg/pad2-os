#!/usr/bin/env python3
"""Layer managed-entry import/menu over the pinned external-Linux build."""
from pathlib import Path
import shutil
import os
lib=Path('Silicon/Silicium/SiliciumPkg/Library/BootManagerLib')
for name in ['Pad2BootImport.h','Pad2BootSelection.h','Pad2ManagedMenu.h','Pad2MenuPolicy.h','Pad2ShelfIcons.h','Pad2RebootReason.h']:
    shutil.copy2(Path('/storage')/name,lib/name)
p=lib/'Pad2RamBoot.c';s=p.read_text()
if os.environ.get('PAD2_USB_MENU')=='1':
    for name in ['Pad2UsbMenu.h','Pad2UsbPath.h','UsbBootAudit.c']: shutil.copy2('/storage/'+name,lib/name)
    s='#define PAD2_USB_MENU 1\n'+s
if os.environ.get('PAD2_USB_HOST')=='1':
    for name in ['Pad2UsbHost.h','Pad2UsbHostImages.h','Pad2NativeService.h']: shutil.copy2('/storage/'+name,lib/name)
    s='#define PAD2_USB_HOST 1\n'+s
if os.environ.get('PAD2_USB_FIRMWARE')=='1':
    for name in ['Pad2DspIpcRoute.h','Pad2DspStop.h','Pad2DspStopPolicy.h','Pad2DspNativePins.h','Pad2ScmObserver.h','Pad2UsbNativeRelease.h','Pad2UsbTrace.h','Pad2UsbTraceUi.h','Pad2UsbPortSnapshot.h','Pad2UsbPortAuditUi.h','Pad2UsbPower.h','Pad2UsbPowerSession.h','Pad2UsbPlug.h','Pad2UsbHostQuiesce.h','Pad2UsbPowerTypes.h','Pad2UsbPowerNativeOffsets.h','Pad2UsbPilStop.h','Pad2UsbOsRestore.h','Pad2UsbOsRestorePolicy.h','Pad2UsbHandoff.h','Pad2UsbShutdown.h']:shutil.copy2('/storage/'+name,lib/name)
    s='#define PAD2_USB_FIRMWARE 1\n'+s
    if '#define PAD2_DSP_STOP_HANDSHAKE 1' in Path('/storage/Pad2UsbPowerNativeOffsets.h').read_text():
        import subprocess,sys
        subprocess.run([sys.executable,'/storage/isolate-dsp-stop.py','--work','.',
                        '--report','/out/dsp-isolation.json'],check=True)

if os.environ.get('PAD2_POWER_ACTIONS')=='1':
    shutil.copy2('/storage/Pad2PowerActions.h',lib/'Pad2PowerActions.h')
    s='#define PAD2_POWER_ACTIONS 1\n'+s
if os.environ.get('PAD2_SHUTDOWN_NOTIFY')=='1':
    shutil.copy2('/storage/Pad2ShutdownNotify.h',lib/'Pad2ShutdownNotify.h')
    s='#define PAD2_SHUTDOWN_NOTIFY 1\n'+s
if os.environ.get('PAD2_SHUTDOWN_CHANNEL')=='1':
    for name in ['Pad2ShutdownChannel.h','Pad2ShutdownChannelImage.h']:
        shutil.copy2('/storage/'+name,lib/name)
    s='#define PAD2_SHUTDOWN_CHANNEL 1\n'+s
if os.environ.get('PAD2_FIRMWARE_PREFLIGHT')=='1':
    for name in ['Pad2FirmwarePreflight.h','Pad2FirmwareSourceData.h']:
        shutil.copy2('/storage/'+name,lib/name)
    s='#define PAD2_FIRMWARE_PREFLIGHT 1\n'+s
if os.environ.get('PAD2_FIRMWARE_SOURCE_PROBE')=='1':
    for name in ['Pad2FirmwareRamFs.h','Pad2FirmwareSourceProbe.h']:
        shutil.copy2('/storage/'+name,lib/name)
    s='#define PAD2_FIRMWARE_SOURCE_PROBE 1\n'+s
if os.environ.get('PAD2_FIRMWARE_LOAD_PROBE')=='1':
    for name in ['Pad2FirmwareLoad.h','Pad2FirmwareLoadPolicy.h']:
        shutil.copy2('/storage/'+name,lib/name)
    for name in ['Pad2VcsDeferred.h','Pad2VcsRegistry.h','Pad2NativeService.h','Pad2OsByte.h','Pad2OsBytePolicy.h','Pad2OsMemory.h','Pad2FirmwareCombinedPolicy.h','Pad2FirmwarePowerOff.h','Pad2VcsImage.h']:
        if Path('/storage/'+name).exists(): shutil.copy2('/storage/'+name,lib/name)
    s='#define PAD2_FIRMWARE_LOAD_PROBE 1\n'+s
a=s.index('STATIC VOID Pad2MenuPaint(');b=s.index('VOID EFIAPI Pad2JumpAndroid',a);s=s[:a]+s[b:]
needle='#include "Pad2ExternalLinuxFiles.h"'
assert s.count(needle)==1
s=s.replace(needle,needle+'\n#include "Pad2ManagedMenu.h"')
needle='  Choice = Pad2Choose(AndroidReady);'
assert s.count(needle)==1
s=s.replace(needle,'  EFI_HANDLE Esp=Pad2StorageProbe();\n#ifdef PAD2_USB_HOST\n  mPad2UsbInternalReady=TRUE;\n#endif\n  Pad2ImportEntries(Esp);\n  Choice = Pad2ChooseManaged(AndroidReady);')
needle='    EFI_HANDLE Esp=Pad2StorageProbe();'
assert s.count(needle)==1
s=s.replace(needle,'    // Reuse the read-only storage session opened for saved entries.')
s=s.replace('OnePlus Pad 2: RAM-only UEFI Linux test','OnePlus Pad 2: UEFI boot menu')
p.write_text(s);shutil.copy2(p,'/out/built-Pad2RamBoot.c')

r=lib/"Pad2MenuRender.h"
r.write_text(r.read_text().replace("static void Pad2DrawMenu(","static inline void Pad2DrawMenu("))

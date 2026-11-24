#!/usr/bin/env python3
"""Layer the ABL boot-mode policy over the v26 power-action managed menu.

ABL marks why it started the tablet with oplusboot.mode=<mode> in bootargs.
With a cable attached, the PMIC turns the tablet back on after every shutdown
(PON log: PS_HOLD shutdown, then USB_CHARGER trigger 0x71C2) and ABL starts a
charger boot. Like the old selector's boot-mode policy (now removed), the
menu is shown only for normal/reboot (or when no mode is present); any other
mode goes straight to native Android with ABL's original data, so stock
charger, alarm and crash handling run unchanged.

One exception: oplusboot.mode=modem (restart reason 0x28) is what Linux's
caihong-restart shutdown hook leaves on a plain Linux restart. It shows the
menu with the countdown on the first Linux entry, so a restart from Linux
returns to Linux. Android's own plain restart reports "reboot" (it passes
"userrequested", which its kernel writes as 0x3E), so it can't be told apart
from other restarts; only a modem-crash restart of Android also reports
"modem", and that then counts down to Linux instead of going quietly to
Android.

Also records which Android-data check failed and shows it with the ABL mode,
instead of the generic "Android boot data unavailable".
Applied after patch-managed-menu.py; edits only the copied build sources.
"""
from pathlib import Path
import os
import re
import shutil

lib = Path('Silicon/Silicium/SiliciumPkg/Library/BootManagerLib')
p = lib / 'Pad2RamBoot.c'
s = p.read_text()


def once(text, needle, new):
    assert text.count(needle) == 1, needle
    return text.replace(needle, new)


# 1. Number each rejection inside Pad2AndroidDataReady.
start = s.index('STATIC BOOLEAN Pad2AndroidDataReady(VOID) {')
end = s.index('\n}\n', start) + 3
body = s[start:end]
parts = body.split('return FALSE;')
assert len(parts) == 9, len(parts) - 1  # eight known rejection points
body = parts[0]
for code, rest in enumerate(parts[1:], 1):
    body += '{mPad2AndroidReject=%dU;return FALSE;}' % code + rest
body = body.replace('{\n', '{\n  mPad2AndroidReject=0U;\n', 1)
s = s[:start] + body + s[end:]

# 2. State and helpers, declared before the menu header that reads them.
helpers = r'''STATIC UINT32 mPad2AndroidReject = 99U; /* 99: check not run */
STATIC CHAR8 mPad2BootMode[24];         /* empty: no oplusboot.mode token */
STATIC CHAR8 mPad2AndroidNotice[96];
/* Quiet until the boot-mode decision: a charger/alarm/crash boot leaves ABL's
   own screen untouched. Pad2Stop always speaks. */
STATIC BOOLEAN mPad2Quiet = TRUE;
STATIC VOID Pad2QuietTrace (UINTN Stage, UINT64 Value) {
  if (!mPad2Quiet) Pad2Trace (Stage, Value);
}
#define Pad2Trace(S,V) Pad2QuietTrace((S),(V))
/* Shut down goes through the installed Linux: ABL only starts off-mode
   charging after a cable power-on if allow_kpoc was left in oplusreserve1,
   and Linux's caihong-kpoc shutdown hook writes it (SAFETY.md rule 3b).
   This firmware has no write path to that disk and does not get one. */
STATIC BOOLEAN mPad2LinuxPowerOff;
'''

poweroff = r'''STATIC VOID Pad2AppendPowerOff(CHAR16 **Command, UINTN *CommandBytes) {
  STATIC CONST CHAR16 Suffix[] = L" quiet systemd.unit=poweroff.target";
  UINTN Chars, Bytes;
  CHAR16 *New;
  if (*Command == NULL || *CommandBytes < sizeof(CHAR16) || (*CommandBytes & 1) ||
      *CommandBytes > 0x10000) Pad2Stop(L"Power-off command line", EFI_COMPROMISED_DATA);
  Chars = *CommandBytes / sizeof(CHAR16) - 1;
  if ((*Command)[Chars] != 0) Pad2Stop(L"Power-off command terminator", EFI_COMPROMISED_DATA);
  Bytes = Chars * sizeof(CHAR16) + sizeof(Suffix);
  New = AllocatePool(Bytes);
  if (New == NULL) Pad2Stop(L"Power-off command line", EFI_OUT_OF_RESOURCES);
  CopyMem(New, *Command, Chars * sizeof(CHAR16));
  CopyMem(New + Chars, Suffix, sizeof(Suffix));
  *Command = New; *CommandBytes = Bytes;
}
'''
s = once(s, 'STATIC CHAR16 *mAndroidArgs;\n', 'STATIC CHAR16 *mAndroidArgs;\n' + helpers)
s = once(s, 'STATIC VOID Pad2Message (CHAR16 *Text) {\n',
         'STATIC VOID Pad2Message (CHAR16 *Text) {\n  if (mPad2Quiet) return;\n')
s = once(s, '  Pad2Message(Buffer);\n  Pad2Trace (0xEF, Status);\n',
         '  mPad2Quiet = FALSE;\n  Pad2Message(Buffer);\n  Pad2Trace (0xEF, Status);\n')

reader = r'''/* Read ABL's oplusboot.mode token from the saved bootloader FDT.
   Uses the same identity/size checks as Pad2AndroidDataReady; never writes. */
STATIC VOID Pad2ReadBootMode(VOID) {
  INT32 Chosen, Len;
  CONST CHAR8 *Args, *At;
  UINTN I;
  mPad2BootMode[0] = 0;
  if (mAndroidFdt != mPad2Base+mPad2Header->SavedFdtOffset ||
      mSavedFdtBytes<40 || mSavedFdtBytes>mPad2Header->SavedFdtCapacity ||
      FdtCheckHeader(mAndroidFdt)!=0 || FdtTotalSize(mAndroidFdt)!=mSavedFdtBytes) return;
  Chosen=FdtPathOffset(mAndroidFdt,"/chosen"); if(Chosen<0) return;
  Args=FdtGetProp(mAndroidFdt,Chosen,"bootargs",&Len);
  if(!Args || Len<1 || Len>8192 || Args[Len-1]!=0 || AsciiStrLen(Args)!=(UINTN)Len-1) return;
  for (At=Args; (At=AsciiStrStr(At,"oplusboot.mode="))!=NULL; At+=15) {
    if (At!=Args && At[-1]!=' ') continue;
    At+=15;
    for (I=0; I+1<sizeof(mPad2BootMode) && At[I] && At[I]!=' '; ++I) mPad2BootMode[I]=At[I];
    mPad2BootMode[I]=0;
    if (At[I] && At[I]!=' ') { mPad2BootMode[0]='?'; mPad2BootMode[1]=0; } /* overlong */
    return;
  }
}
/* Restart reason 0x28, left by Linux's caihong-restart hook. */
STATIC BOOLEAN Pad2BootModeLinuxRestart(VOID) {
  return AsciiStrCmp(mPad2BootMode,"modem")==0;
}
/* The menu is for plain boots only, as in the selector's policy, plus Linux restarts. */
STATIC BOOLEAN Pad2BootModeShowsMenu(VOID) {
  return mPad2BootMode[0]==0 ||
         AsciiStrCmp(mPad2BootMode,"normal")==0 ||
         AsciiStrCmp(mPad2BootMode,"reboot")==0 ||
         Pad2BootModeLinuxRestart();
}
'''
s = once(s, 'VOID EFIAPI Pad2JumpAndroid(UINTN Entry, UINTN Fdt);\n',
         reader + poweroff + 'VOID EFIAPI Pad2JumpAndroid(UINTN Entry, UINTN Fdt);\n')
s = once(s, '    Pad2PrepareExternalLinuxFiles(Esp,&Dtb,&Command,&KernelBytes,&CommandBytes);\n',
         '    Pad2PrepareExternalLinuxFiles(Esp,&Dtb,&Command,&KernelBytes,&CommandBytes);\n'
         '    if (mPad2LinuxPowerOff) Pad2AppendPowerOff(&Command,&CommandBytes);\n'
         '#ifdef PAD2_USB_PMIC_EVENTS_RVA\n'
         '    Pad2UsbLogAppend(&Command,&CommandBytes);\n'
         '#endif\n')

# 3. Policy: before storage starts or the menu draws.
s = once(s, '  AndroidReady = Pad2AndroidDataReady();\n',
         '  AndroidReady = Pad2AndroidDataReady();\n'
         '  Pad2ReadBootMode();\n'
         '  if (mPad2AndroidReject==7U)\n'
         '    AsciiSPrint(mPad2AndroidNotice,sizeof(mPad2AndroidNotice),\n'
         '      "Recovery/fastbootd requested: can\'t start here. Choose Linux.");\n'
         '  else\n'
         '    AsciiSPrint(mPad2AndroidNotice,sizeof(mPad2AndroidNotice),\n'
         '      "Android data unavailable (check %u, mode %a).",\n'
         '      mPad2AndroidReject,mPad2BootMode[0]?mPad2BootMode:"none");\n'
         '  if (AndroidReady && !Pad2BootModeShowsMenu()) Pad2BootAndroidNative(); // Quiet; does not return.\n'
         '  mPad2Quiet = FALSE;\n'
         '  Pad2Message(L"\\r\\nOnePlus Pad 2: UEFI boot menu\\r\\n");\n')
# 4. On a quiet (non-menu) handoff, blank the splash buffer before leaving.
#    The DXE core's driver trace and stage markers (outside this file) draw on
#    every boot, and DRAM keeps much of the previous boot's picture across a
#    short PMIC power cycle, so ABL's charging image arrives already overdrawn.
#    Android's charger UI draws its own screen once it starts.
s = once(s, '  Pad2Message(L"Starting Android with its original bootloader data.\\r\\n");\n',
         '  if (mPad2Quiet) {\n'
         '    ZeroMem((VOID *)(UINTN)0xD5100000, 3000*2120*4);\n'
         '    WriteBackDataCacheRange((VOID *)(UINTN)0xD5100000, 3000*2120*4);\n'
         '  }\n'
         '  Pad2Message(L"Starting Android with its original bootloader data.\\r\\n");\n')
p.write_text(s)
shutil.copy2(p, '/out/built-Pad2RamBoot.c')

# 5. No early-boot debug drawing in this daily build. The DXE driver trace and
#    the SEC/BDS stage markers paint over ABL's screen before the boot-mode
#    decision. Traces become no-ops (as in patch-clean-display.py); the marker
#    at stage 5 (MMU on, caches usable) blanks the splash buffer once, so
#    neither debug output nor DRAM left over from the previous boot is shown.
#    Trace builds remain available without --boot-mode-policy.
for t in Path('.').rglob('Pad2DxeTrace.h'):
    t.write_text('''#ifndef PAD2_DXE_TRACE_H
#define PAD2_DXE_TRACE_H
STATIC inline VOID Pad2Trace(UINTN Stage, UINT64 Value) { (VOID)Stage; (VOID)Value; }
STATIC inline VOID Pad2TraceDriver(UINTN Stage, CONST EFI_GUID *Guid, UINT64 Value) {
  (VOID)Stage; (VOID)Guid; (VOID)Value;
}
#endif
''')
markers = list(Path('.').rglob('Pad2Markers.h'))
assert markers
for t in markers:
    t.write_text('''#include <Library/ArmLib.h>
#include <Library/CacheMaintenanceLib.h>
STATIC VOID Pad2Mark(UINTN Stage) {
  volatile UINT64 *P = (volatile UINT64 *)(UINTN)0xD5100000;
  UINTN I;
  if (Stage != 5) return;
  for (I = 0; I < (3000*2120*4)/8; ++I) P[I] = 0;
  WriteBackDataCacheRange((VOID *)(UINTN)0xD5100000, 3000*2120*4);
  ArmDataSynchronizationBarrier();
}
''')

# 6. The BootShim (first code after ABL) draws its own entry markers and a
#    load-address bar pattern in assembly. Replace them with a blank of the
#    splash buffer, so ABL's screen goes straight to black. Clean each 16-byte
#    store to memory, as the original markers did, without assuming MMU/cache
#    state or a cache-line size.
shim = Path('BootShim/BootShim.S')
t = shim.read_text()
a = t.index('_Start:\n  PAD2_MARK 0, 0x00FFFFFF\n')
b = t.index('  /* PAD2_SHIM_HALT_POINT */\n', a)
t = t[:a] + '''_Start:
  /* Pad2 boot-mode build: blank the 3000x2120 BGRX splash buffer. */
  ldr x9, =0xD5100000
  ldr x10, =(0xD5100000 + 3000 * 2120 * 4)
_Pad2Blank:
  stp xzr, xzr, [x9]
  dc cvac, x9
  add x9, x9, #16
  cmp x9, x10
  b.lo _Pad2Blank
  dsb sy
''' + t[b:]
t = once(t, '  PAD2_MARK 1, 0x0000FFFF\n', '')
shim.write_text(t)

stock_ufs = os.environ.get('PAD2_STOCK_UFS') == '1'
if stock_ufs:
    # 7. Platform UFS driver, unmodified (Mu-Silicium UFSDxe.patched.efi, as
    #    upstream ports dispatch it). Read-only is enforced with the standard
    #    EFI_BLOCK_IO_MEDIA.ReadOnly field on every LUN before any consumer
    #    starts; PartitionDxe children inherit it and FAT mounts read-only.
    #    LUN 5 (sdf) is remembered for the single Shut down write.
    sp = lib / 'Pad2StorageProbe.h'
    u = sp.read_text()
    u = once(u, '#include "Pad2RestrictedDriver.h"\n',
             '#include "Pad2RestrictedDriver.h" /* PAD2_STOCK_UFS: unmodified platform UFSDxe */\n'
             'STATIC EFI_BLOCK_IO_PROTOCOL *mPad2ReserveIo;\n')
    u = once(u, '  /* Validate EVERY published device before issuing the first read. */\n',
             '  /* Stock driver: mark every LUN read-only before anything reads or binds. */\n'
             '  for(I=0;I<Count;++I) {\n'
             '    EFI_BLOCK_IO_PROTOCOL *Io=NULL;\n'
             '    Status=gBS->HandleProtocol(Handles[I],&BlockGuid,(VOID **)&Io);\n'
             '    if(EFI_ERROR(Status) || Io==NULL || Io->Media==NULL)Pad2Stop(L"UFS LUN interface",EFI_DEVICE_ERROR);\n'
             '    Io->Media->ReadOnly=TRUE;\n'
             '    if(Io->Media->BlockSize==4096 && Io->Media->LastBlock==146431ULL) {\n'
             '      if(mPad2ReserveIo!=NULL)Pad2Stop(L"Unique reserve LUN",EFI_COMPROMISED_DATA);\n'
             '      mPad2ReserveIo=Io;\n'
             '    }\n'
             '  }\n'
             '  /* Validate EVERY published device before issuing the first read. */\n')
    u = u.replace('Pad2Message(L"Starting restricted storage driver...\\r\\n");',
                  'Pad2Message(L"Starting platform UFS driver (read-only media)...\\r\\n");')
    sp.write_text(u)
    s = p.read_text()
    s = once(s, '#include "Pad2ManagedMenu.h"\n', '#include "Pad2KpocFlag.h"\n#include "Pad2ManagedMenu.h"\n')
    s = '#define PAD2_STOCK_UFS 1\n' + s
    # Android handoff with the stock driver hung after "Starting Android...".
    # Its timer/async events may change the memory map between GetMemoryMap
    # and ExitBootServices more often than the old 3 attempts allow (the Linux
    # EFI stub, which works, retries). Retry like the spec intends, and leave
    # a boot-services-free marker in the splash buffer on the menu path if the
    # exit fails: red = retries exhausted, magenta = GetMemoryMap failed,
    # yellow = other exit error. (A green success bar used to be drawn too;
    # it showed as a green square on every Android start, owner 2026-11-17.)
    s = once(s, '  // No console, allocation or other boot-service calls after the first exit attempt.\n'
                '  for(UINTN Attempt=0;Attempt<3;++Attempt) {\n',
             '  // No console, allocation or other boot-service calls after the first exit attempt.\n'
             '  for(UINTN Attempt=0;Attempt<64;++Attempt) {\n')
    s = once(s, '    if(EFI_ERROR(Status)) {Pad2Trace(0xE5,Status);CpuDeadLoop();}\n'
                '    Status=gBS->ExitBootServices(gImageHandle,Key);\n'
                '    if(!EFI_ERROR(Status)) {\n'
                '      Pad2Trace(0xB7,Target);\n',
             '    if(EFI_ERROR(Status)) {Pad2HandoffBar(0x00FF00FF,64);CpuDeadLoop();}\n'
             '    Status=gBS->ExitBootServices(gImageHandle,Key);\n'
             '    if(!EFI_ERROR(Status)) {\n'
             '      Pad2Trace(0xB7,Target);\n')
    s = once(s, '    if(Status!=EFI_INVALID_PARAMETER) {Pad2Trace(0xE6,Status);CpuDeadLoop();}\n'
                '  }\n'
                '  Pad2Trace(0xE7,Status);CpuDeadLoop();\n',
             '    if(Status!=EFI_INVALID_PARAMETER) {Pad2HandoffBar(0x00FFFF00,64);CpuDeadLoop();}\n'
             '  }\n'
             '  Pad2HandoffBar(0x00FF0000,64);CpuDeadLoop();\n')
    s = once(s, 'VOID EFIAPI Pad2JumpAndroid(UINTN Entry, UINTN Fdt);\n',
             '/* Direct splash-buffer write; usable after ExitBootServices. */\n'
             'STATIC VOID Pad2HandoffBar(UINT32 Color, UINTN Units) {\n'
             '  UINTN X, Y, W = (Units > 64 ? 64 : Units) * 40;\n'
             '  if (mPad2Quiet) return;\n'
             '  for (Y = 40; Y < 120; ++Y) {\n'
             '    volatile UINT32 *Row = (volatile UINT32 *)(UINTN)(0xD5100000 + Y * 12000);\n'
             '    for (X = 40; X < 40 + W; ++X) Row[X] = Color;\n'
             '    WriteBackDataCacheRange((VOID *)(UINTN)(0xD5100000 + Y * 12000), 12000);\n'
             '  }\n'
             '}\n'
             'VOID EFIAPI Pad2JumpAndroid(UINTN Entry, UINTN Fdt);\n')
    p.write_text(s)
    shutil.copy2(p, '/out/built-Pad2RamBoot.c')
    shutil.copy2('/storage/Pad2KpocFlag.h', lib / 'Pad2KpocFlag.h')
    shutil.copy2(sp, '/out/built-Pad2StorageProbe.h')

# 9. Plain words at the handoff (owner, 2026-11-17). After a choice, one
#    full-screen "Starting <entry>" stays up until the OS draws its own screen
#    (Android's kernel takes ~10 s to do so); the console's progress lines are
#    suppressed. Any failure clears it and prints the reason at the top left.
s = p.read_text()
s = once(s, 'STATIC BOOLEAN mPad2LinuxPowerOff;\n',
         'STATIC BOOLEAN mPad2LinuxPowerOff;\n'
         'STATIC BOOLEAN mPad2Handoff;        /* "Starting ..." screen is up */\n'
         'STATIC CHAR8 mPad2StartLabel[64];   /* chosen entry, set by the menu */\n')
s = once(s, 'STATIC VOID Pad2Message (CHAR16 *Text) {\n  if (mPad2Quiet) return;\n',
         'STATIC VOID Pad2Message (CHAR16 *Text) {\n  if (mPad2Quiet || mPad2Handoff) return;\n')
s = once(s, '  mPad2Quiet = FALSE;\n  Pad2Message(Buffer);\n',
         '  mPad2Quiet = FALSE;\n'
         '  if (mPad2Handoff) {\n'
         '    mPad2Handoff = FALSE;\n'
         '    if (gST->ConOut != NULL) {\n'
         '      gST->ConOut->ClearScreen(gST->ConOut);\n'
         '      gST->ConOut->SetCursorPosition(gST->ConOut,0,0);\n'
         '    }\n'
         '  }\n'
         '  Pad2Message(Buffer);\n')
# USB builds also run patch-clean-display.py first, which rewords these two lines.
s = once(s, 'STOP: %s failed: %r' if 'STOP: %s failed: %r' in s else 'PAD2 RAM TEST: %s failed: %r', '%s failed (%r).')
s = once(s, 'Operation stopped. Physical reset required.' if 'Operation stopped. Physical reset required.' in s
         else 'Linux file boot stopped. Physical reset required.', 'Restart the tablet to try again.')
s = once(s, 'Pad2Message(L"Starting Android with its original bootloader data.\\r\\n");',
         'Pad2Message(L"Starting Android.\\r\\n");')
# The screen itself (icon and text) is Pad2ShelfStarting in Pad2ManagedMenu.h.
# Console text from here on (and in EFI applications) starts at the top left.
s = s.replace('Rows<=10', 'Rows==0').replace('SetCursorPosition(gST->ConOut,0,10)',
                                           'SetCursorPosition(gST->ConOut,0,0)')
s = once(s, '    if(EFI_ERROR(Status)) Pad2Stop(L"Boot message position",Status);\n  }\n',
         '    if(EFI_ERROR(Status)) Pad2Stop(L"Boot message position",Status);\n  }\n'
         '  {\n'
         '    CHAR8 Line[80];\n'
         '    CONST CHAR8 *Name=mPad2StartLabel[0]?mPad2StartLabel:(Choice==1?"Android":"Linux");\n'
         '    if (mPad2LinuxPowerOff) { AsciiStrCpyS(Line,sizeof(Line),"Shutting down"); mPad2StartKind=Pad2KindPower; }\n'
         '    else AsciiSPrint(Line,sizeof(Line),"Starting %a",Name);\n'
         '    Pad2ShelfStarting(Line);\n'
         '    mPad2Handoff = TRUE;\n'
         '  }\n')
p.write_text(s)
shutil.copy2(p, '/out/built-Pad2RamBoot.c')
sp = lib / 'Pad2StorageProbe.h'
u = sp.read_text().replace('SetCursorPosition(gST->ConOut,0,10)', 'SetCursorPosition(gST->ConOut,0,0)')
sp.write_text(u)
shutil.copy2(sp, '/out/built-Pad2StorageProbe.h')
# Top-left console for every mode, as patch-clean-display.py does: the daily
# build never had it, so EFI applications drew a centred 80x25 block.
consoles = list(Path('Mu_Basecore').rglob('GraphicsConsole.c'))
assert len(consoles) == 1, consoles
g = consoles[0].read_text()
g, n = re.subn(r'(NewModeBuffer\[ValidCount\]\.Delta[XY]\s*=)[^;]+;', r'\1 0;', g)
assert n == 6, n
consoles[0].write_text(g)

m = lib / 'Pad2ManagedMenu.h'
t = m.read_text()
t = once(t, 'Notice="Android boot data unavailable. Choose another entry.";',
         'Notice=mPad2AndroidNotice;')
if stock_ufs:
    # Shut down (device action 1): set the flag natively, then power off.
    shutdown = ('          Pad2ManagedPaint(State.Selected,Count,"Shutting down...");\n'
                '#ifdef PAD2_USB_DAILY\n'
                '          Pad2UsbEndQuietly(); /* USB teardown before the persistent flag, screen kept */\n'
                '#elif defined(PAD2_USB_FIRMWARE)\n'
                '          Pad2UsbChildReturned(); /* USB teardown before the persistent flag */\n'
                '#endif\n'
                '          EFI_STATUS KpocStatus=Pad2SetKpocFlag();\n'
                '          if(!EFI_ERROR(KpocStatus)){Pad2RunPowerAction(1);KpocStatus=EFI_DEVICE_ERROR;mPad2KpocStep="power-off returned";}\n'
                '          AsciiSPrint(Message,sizeof(Message),"Shut down stopped: %a (0x%lx).",\n'
                '            mPad2KpocStep?mPad2KpocStep:"unknown",(UINT64)KpocStatus);\n'
                '          Notice=Message;Previous=-1;Shown=-2;mPad2MenuDirty=TRUE;State.Armed=0;Automatic=0;\n'
                '          continue;\n')
else:
    # Shut down (device action 1) starts the installed Linux to power off.
    shutdown = ('          Pad2ManagedPaint(State.Selected,Count,"Shutting down through Linux...");\n'
                '          mPad2LinuxPowerOff=TRUE;return 0;\n')
t = once(t, '        Pad2ManagedPaint(State.Selected,Count,"Performing device action...");\n',
         '        if((UINTN)Result-BootCount\n'
         '#ifdef PAD2_USB_MENU\n'
         '           -Pad2UsbTiles()\n'
         '#endif\n'
         '           ==1){\n' + shutdown +
         '        }\n'
         '        Pad2ManagedPaint(State.Selected,Count,"Performing device action...");\n')
# 8. A Linux restart counts down to the first Linux entry (menu order) instead
#    of entry 0; the saved default and every other start are unchanged.
t = once(t, '  unsigned Timeout=mPad2Managed && mPad2Entries.Registry.HasTimeout?mPad2Entries.Registry.Timeout:5;\n',
         '  UINTN Target=0;\n'
         '  if(Pad2BootModeLinuxRestart()) {\n'
         '    if(!mPad2Managed)Target=1; /* recovery choices: Android, Linux */\n'
         '    else for(UINTN I=0;I<mPad2Entries.Count;++I){\n'
         '      UINTN B=0;CONST UINT8 *E=Pad2Entry(I,&B);\n'
         '      if(Pad2EntryKind(E,B)==1){Target=I;break;}\n'
         '    }\n'
         '    if(Target!=0){State.Selected=(unsigned)Target;if(!mPad2EntryWarning)Automatic=1U;}\n'
         '  }\n'
         '  unsigned Timeout=mPad2Managed && mPad2Entries.Registry.HasTimeout?mPad2Entries.Registry.Timeout:5;\n')
t = once(t, '      if(Kind==0 && AndroidReady)return 1; /* Existing native dispatch. */\n',
         '      if(Kind==0 || Kind==1){Pad2EntryLabel((UINTN)Result,mPad2StartLabel);mPad2StartKind=Pad2ShelfKind((UINTN)Result);}\n'
         '      if(Kind==0 && AndroidReady)return 1; /* Existing native dispatch. */\n')
t = once(t, 'if(Seconds>0){Pad2EntryLabel(0,Label);', 'if(Seconds>0){Pad2EntryLabel(Target,Label);')
t = once(t, '    if(Seconds==0 && State.Armed)Result=0;\n', '    if(Seconds==0 && State.Armed)Result=(INTN)Target;\n')
m.write_text(t)
shutil.copy2(m, '/out/built-Pad2ManagedMenu.h')
print('boot-mode policy applied')

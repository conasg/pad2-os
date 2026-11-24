#!/usr/bin/env python3
"""Opt-in presentation layer, applied only after baseline source verification.

No hardware, storage, power or boot-policy changes. Keep the original trace
build selectable for early-firmware fault isolation.
"""
from pathlib import Path
import re
import shutil

lib = Path('Silicon/Silicium/SiliciumPkg/Library/BootManagerLib')
p = lib / 'Pad2RamBoot.c'
s = p.read_text()
needle = 'STATIC VOID Pad2Message (CHAR16 *Text) {'
assert s.count(needle) == 1
s = s.replace(needle, '''STATIC VOID Pad2DiagnosticScreen(VOID) {
  // The menu paints the framebuffer directly, outside SimpleTextOut's state.
  // Clear both surfaces before returning ownership to the text console.
  Pad2Rect((UINT32 *)(UINTN)0xD5100000,0,0,PAD2_UI_WIDTH,PAD2_UI_HEIGHT,0);
  WriteBackDataCacheRange((VOID *)(UINTN)0xD5100000,PAD2_UI_WIDTH*PAD2_UI_HEIGHT*4);
  if(gST->ConOut!=NULL) {
    gST->ConOut->SetAttribute(gST->ConOut,EFI_TEXT_ATTR(EFI_LIGHTGRAY,EFI_BLACK));
    gST->ConOut->ClearScreen(gST->ConOut);
    gST->ConOut->EnableCursor(gST->ConOut,FALSE);
    gST->ConOut->SetCursorPosition(gST->ConOut,0,0);
  }
}

''' + needle)
s = s.replace('Linux file boot stopped. Physical reset required.',
              'Operation stopped. Physical reset required.')
s = s.replace('PAD2 RAM TEST: %s failed: %r', 'STOP: %s failed: %r')
s = s.replace('Rows<=10', 'Rows==0').replace('SetCursorPosition(gST->ConOut,0,10)',
                                           'SetCursorPosition(gST->ConOut,0,0)')
s = re.sub(r'    // Direct stage diagnostics.*?    Status=gST->ConOut->QueryMode',
           '    // Readable console begins at the top left.\n    Status=gST->ConOut->QueryMode', s, flags=re.S)
p.write_text(s)
shutil.copy2(p, '/out/built-Pad2RamBoot.c')

p = lib / 'Pad2PowerActions.h'
s = p.read_text()
needle = '  if(Action>=PAD2_POWER_ACTION_COUNT)return EFI_INVALID_PARAMETER;'
assert s.count(needle) == 1
p.write_text(s.replace(needle, needle+'\n  Pad2DiagnosticScreen();'))
p = lib / 'Pad2StorageProbe.h'
s = p.read_text().replace('SetCursorPosition(gST->ConOut,0,10)',
                          'SetCursorPosition(gST->ConOut,0,0)')
p.write_text(s)

# Top-left alignment replaces centred 80-column diagnostics. Glyph scaling
# remains the already-qualified three-times scale from the retained baseline.
consoles = list(Path('Mu_Basecore').rglob('GraphicsConsole.c'))
assert len(consoles) == 1, consoles
p = consoles[0]
s = p.read_text()
s, n = re.subn(r'(NewModeBuffer\[ValidCount\]\.Delta[XY]\s*=)[^;]+;', r'\1 0;', s)
assert n == 6, n
p.write_text(s)

# These callbacks must not paint over menu/application/OS-owned screens.
traces = list(Path('.').rglob('Pad2DxeTrace.h'))
assert traces
for p in traces:
    p.write_text('''#ifndef PAD2_DXE_TRACE_H
#define PAD2_DXE_TRACE_H
STATIC inline VOID Pad2Trace(UINTN Stage, UINT64 Value) { (VOID)Stage; (VOID)Value; }
STATIC inline VOID Pad2TraceDriver(UINTN Stage, CONST EFI_GUID *Guid, UINT64 Value) {
  (VOID)Stage; (VOID)Guid; (VOID)Value;
}
#endif
''')

# Nine existing startup milestones, not a time estimate. Fill one continuous
# centred track near the bottom; no additional animation or boot delay.
markers = list(Path('.').rglob('Pad2Markers.h'))
assert markers
for p in markers:
    p.write_text('''#include <Library/ArmLib.h>
#include <Library/CacheMaintenanceLib.h>
STATIC VOID Pad2Mark(UINTN Stage) {
  UINTN X,Y,Done=(Stage>9?9:Stage)*120;
  for(Y=1980;Y<1998;++Y) {
    volatile UINT32 *Row=(volatile UINT32 *)(UINTN)(0xD5100000+Y*12000+960*4);
    for(X=0;X<1080;++X)Row[X]=X<Done?0x0074B9E8:0x00202E3C;
    WriteBackDataCacheRange((VOID *)Row,1080*4);
  }
  ArmDataSynchronizationBarrier();
}
''')
print(f'Clean display: {len(traces)} trace headers, {len(markers)} startup indicator headers')

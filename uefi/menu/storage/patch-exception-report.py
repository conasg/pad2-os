#!/usr/bin/env python3
"""Research builds: print the fault registers on the framebuffer serial port.

Release builds compile out DEBUG, so the AArch64 exception handlers only print
"<type> Exception at <ELR>". This adds one always-on line with ESR, FAR, LR, SP
and X0..X3 through SerialPortWrite (FrameBufferSerialPortLib on this platform).
"""
from pathlib import Path

C = 'SystemContext.SystemContextAArch64->'
# FrameBufferSerialPortLib redraws every line on one row, so the last write is the one
# that stays on screen: registers first, then a short ESR/FAR/ELR line.
LINE = (f'  CharCount = AsciiSPrint (Buffer, sizeof (Buffer), "X0 %lx X1 %lx LR %lx SP %lx\\n", '
        f'{C}X0, {C}X1, {C}LR, {C}SP);\n'
        '  SerialPortWrite ((UINT8 *)Buffer, CharCount); /* Pad2 exception report */\n'
        f'  CharCount = AsciiSPrint (Buffer, sizeof (Buffer), "ESR %lx FAR %lx ELR %lx\\n", '
        f'{C}ESR, {C}FAR, {C}ELR);\n'
        '  SerialPortWrite ((UINT8 *)Buffer, CharCount);\n')

files = [
    'Common/Mu/MsCorePkg/Library/MemoryProtectionExceptionHandlerLib/MemoryProtectionExceptionHandlerLibAArch64.c',
    'Mu_Basecore/UefiCpuPkg/Library/CpuExceptionHandlerLib/AArch64/CpuExceptionHandlerLib.c',
]
for name in files:
    p = Path(name)
    t = p.read_text()
    anchor = 'Exception at 0x%016lx\\n", '
    at = t.index(anchor)
    end = t.index('SerialPortWrite ((UINT8 *)Buffer, CharCount);\n', at) + len('SerialPortWrite ((UINT8 *)Buffer, CharCount);\n')
    assert t.count(anchor) == 1 and 'Pad2 exception report' not in t, name
    p.write_text(t[:end] + LINE + t[end:])
print('exception report applied')

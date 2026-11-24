#!/usr/bin/env python3
"""Render the existing trace row contiguously, flushing once per scanline.

Prepare a header or apply it to exact pinned headers in a disposable build tree.
Preserves every pixel, glyph size, message, stage and final barrier. No hardware
timing claim; early cache maintenance still requires future device qualification.
"""
import argparse
import hashlib
from pathlib import Path

PIN='d95fa3fdf1db96c25431385a7a5aec19b4ee723e6e59f2612467331f9fef0fbf'
PATHS=[
 'Silicon/Silicium/SiliciumPkg/Library/BootManagerLib/Pad2DxeTrace.h',
 'Silicon/Silicium/SiliciumPkg/Sec/Pad2DxeTrace.h',
 'Mu_Basecore/MdeModulePkg/Core/Dxe/DxeMain/Pad2DxeTrace.h',
 'Mu_Basecore/MdeModulePkg/Core/Dxe/Dispatcher/Pad2DxeTrace.h',
 'Mu_Basecore/MdePkg/Library/DxeCoreEntryPoint/Pad2DxeTrace.h',
 'Mu_Basecore/EmbeddedPkg/Library/PrePiLib/Pad2DxeTrace.h',
]


def transform(data):
    if hashlib.sha256(data).hexdigest()!=PIN:
        raise ValueError('trace header is not the exact baseline')
    source=data.decode()
    begin=source.index('  UINTN I, X, Y, K;')
    end=source.index('  PAD2_TRACE_BARRIER ();',begin)
    replacement='''  UINTN I, X, Y, K;
  UINT8 Indices[44];
  for (I = 0; I < 44; ++I) {
    CHAR8 C = Text[I];
    for (K = 0; K < sizeof (Letters) - 1 && Letters[K] != C; ++K) {}
    if (K == sizeof (Letters) - 1) K = sizeof (Letters) - 2;
    Indices[I] = (UINT8)K;
  }
  for (Y = 0; Y < 48; ++Y) {
    volatile UINT32 *Row = (volatile UINT32 *)(PAD2_FB_BASE + (YBase + Y) * 12000 + 64 * 4);
    for (I = 0; I < 44; ++I) {
      K = Indices[I];
      for (X = 0; X < 36; ++X) {
        Row[I * 36 + X] = (X < 30 && Y < 42 && (Glyph[K][X / 6] & (1U << (Y / 6)))) ? 0x00FFFFFF : 0x00000000;
      }
    }
    PAD2_TRACE_FLUSH_ROW (Row, 44 * 36 * 4);
  }
'''
    return (source[:begin]+replacement+source[end:]).encode()


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    group=parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--output',type=Path)
    group.add_argument('--root',type=Path)
    args=parser.parse_args()
    baseline=Path(__file__).resolve().parent.parent/'Pad2DxeTrace.h'
    if args.output:
        if args.output.exists(): parser.error('refusing existing output')
        args.output.parent.mkdir(parents=True,exist_ok=True)
        args.output.write_bytes(transform(baseline.read_bytes()))
    else:
        # Validate every input before changing any file.
        changes={args.root/p:transform((args.root/p).read_bytes()) for p in PATHS}
        for path,data in changes.items(): path.write_bytes(data)
    print('Prepared equivalent trace pixels with contiguous scanline cache flushing.')


if __name__=='__main__': main()

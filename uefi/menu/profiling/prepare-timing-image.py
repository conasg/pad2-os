#!/usr/bin/env python3
"""Package a timing-only firmware derivative with the exact v10 OS payloads.

Offline only; builds the original gzip/native-wrapper path, independently of the
v12 raw-loading comparison. Output remains hardware-unqualified.
"""
import argparse
import gzip
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--baseline', type=Path, required=True)
    p.add_argument('--firmware-shim', type=Path, required=True)
    p.add_argument('--output-dir', type=Path, required=True)
    p.add_argument('--output-name', default='pad2-v13-timing-gzip-avb.img')
    p.add_argument('--variant-note', default='Original v13 timing instrumentation')
    args = p.parse_args()
    if Path(args.output_name).name != args.output_name or not args.output_name.endswith('.img'):
        p.error('output name must be one .img filename')
    if args.output_dir.exists():
        p.error('output directory exists; refusing to replace evidence')
    menu = Path(__file__).resolve().parent.parent
    spec = importlib.util.spec_from_file_location('raw_reference', menu / 'tools/prepare-raw-comparison.py')
    reference = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(reference)
    baseline = args.baseline.resolve()
    original = baseline.read_bytes()
    raw, dtb = reference.extract(original)
    shim = args.firmware_shim.read_bytes()
    if not 0x400000 < len(shim) < 0x800000 or shim[56:60] != b'ARM\x64':
        p.error('unexpected rebuilt shim size or ARM64 header')
    if shim[8:16] != raw[8:16] or shim[24:64] != raw[24:64]:
        p.error('timing comparison must preserve the baseline header contract')
    changed = bytearray(shim + bytes(0x800000 - len(shim)) + raw[0x800000:])
    changed[16:24] = raw[16:24]
    if len(changed) != len(raw) or changed[0x800000:] != raw[0x800000:]:
        raise RuntimeError('OS payload/container span changed')
    compressed = gzip.compress(changed, compresslevel=6, mtime=0)
    compressed = compressed[:9] + b'\xff' + compressed[10:]
    kernel = compressed + dtb
    header = bytearray(original[:4096])
    struct.pack_into('<I', header, 8, len(kernel))
    wrapper = bytes(header) + kernel + bytes(reference.ALIGN(len(kernel)) - len(kernel)) + bytes(4096)
    args.output_dir.mkdir(parents=True)
    output = args.output_dir / args.output_name
    with tempfile.TemporaryDirectory(dir=args.output_dir) as temp:
        source = Path(temp) / 'boot.img'
        source.write_bytes(wrapper)
        result = subprocess.run([sys.executable, str(menu / 'package-install.py'),
                                 '--input', str(source), '--reference', str(baseline),
                                 '--output', str(output)], check=True, text=True, capture_output=True)
    packed = output.read_bytes()
    if packed[:len(wrapper)] != wrapper or gzip.decompress(compressed) != changed:
        raise RuntimeError('packaging round-trip mismatch')
    sha = lambda data: hashlib.sha256(data).hexdigest()
    report = {
        'status': 'OFFLINE ONLY: timing instrument; hardware-unqualified; not for installation',
        'variant': args.variant_note,
        'imageSHA256': sha(packed), 'baselineSHA256': sha(original),
        'firmwareShimSHA256': sha(shim), 'decodedSHA256': sha(changed),
        'osPayloadAreaSHA256': sha(raw[0x800000:]), 'nativeDtbSHA256': sha(dtb),
        'imageBytes': len(packed), 'kernelBytes': len(kernel), 'decodedSpan': len(changed),
        'nativeLoading': 'baseline gzip path; raw-offset comparison is a separate image',
        'scope': ['BootShim/SEC entry counters', 'DXE load/start and diagnostic-rendering counters',
                  'menu entry, first draw and button initialization boundaries',
                  'Linux-only export to chosen/caihong,uefi-profile-v1'],
        'unchanged': ['all embedded OS payload bytes', 'native appended DTB', 'AVB properties',
                      'storage omission', 'default/countdown/input policy', 'native Android handoff'],
        'limits': ['does not time native work before BootShim', 'no measured performance result',
                   'profiling adds counter/recording overhead', 'panel scanout is not measured',
                   'requires fresh full reset before a future RAM-only test'],
    }
    (args.output_dir / 'manifest.json').write_text(json.dumps(report, indent=2) + '\n')
    (args.output_dir / 'avb-packaging.txt').write_text(result.stdout)
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()

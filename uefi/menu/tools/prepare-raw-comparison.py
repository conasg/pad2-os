#!/usr/bin/env python3
"""Offline v10 -> raw load-address comparison. Never communicates with a device.

This narrowly changes compression and ARM64 text_offset, preserving the tested
firmware instructions and OS payloads. Output is unqualified for hardware use.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

BASELINE_SHA = 'd1ff604c2f921e71a87b3d06ed0ad16fd63ab2a161e19ef13b3739b5b9efc1f8'
WINDOW_START, WINDOW_END = 0xa8000000, 0xb8000000
TEXT_OFFSET = 0x80000
PAYLOAD_OFFSET = 0x800000
ALIGN = lambda n: (n + 4095) & ~4095


def sha(data):
    return hashlib.sha256(data).hexdigest()


def extract(image, container=False):
    # container: a storage/make-container.py image, which embeds each build's own shim,
    # so it is checked by structure below (and by its builder) rather than by hash.
    if not container and sha(image) != BASELINE_SHA:
        raise ValueError('input must be the exact qualified v10 artifact')
    if image[:8] != b'ANDROID!' or struct.unpack_from('<I', image, 40)[0] != 4:
        raise ValueError('expected Android header v4')
    size, ramdisk = struct.unpack_from('<II', image, 8)
    signature = struct.unpack_from('<I', image, 1580)[0]
    if ramdisk or signature != 4096:
        raise ValueError('expected no wrapper ramdisk and a 4096-byte zero GKI placeholder')
    signature_start = 4096 + ALIGN(size)
    if image[signature_start:signature_start + signature] != bytes(signature):
        raise ValueError('baseline GKI placeholder is not zero-filled')
    decoder = zlib.decompressobj(31)
    raw = decoder.decompress(image[4096:4096 + size], WINDOW_END - WINDOW_START + 1)
    if not decoder.eof or decoder.unconsumed_tail:
        raise ValueError('truncated or oversized compressed container')
    dtb = decoder.unused_data
    if dtb[:4] != b'\xd0\x0d\xfe\xed' or len(dtb) < 40:
        raise ValueError('missing appended native DTB')
    if struct.unpack_from('>I', dtb, 4)[0] != len(dtb):
        raise ValueError('DTB length mismatch')
    if raw[56:60] != b'ARM\x64' or raw[PAYLOAD_OFFSET:PAYLOAD_OFFSET + 8] != b'PAD2EFI2':
        raise ValueError('wrong shim or payload layout')
    return raw, dtb


def transform(raw, dtb):
    old_offset, span = struct.unpack_from('<QQ', raw, 8)
    if old_offset != 0xa7100000 or span != len(raw):
        raise ValueError('unexpected baseline ARM64 layout')
    load = WINDOW_START + TEXT_OFFSET
    # Conservative offline envelope, not a measurement of the next boot's FDT.
    # Reserve 64 MiB initrd + 2 MiB FDT + two header pages above the container.
    ancillary = 64 * 1024**2 + 2 * 1024**2 + 8192
    if load + max(span, len(raw) + len(dtb)) + ancillary > WINDOW_END:
        raise ValueError('raw container exceeds conservative native load envelope')
    changed = bytearray(raw)
    struct.pack_into('<Q', changed, 8, TEXT_OFFSET)
    if changed[:8] != raw[:8] or changed[16:] != raw[16:]:
        raise AssertionError('unexpected firmware or payload modification')
    return bytes(changed), {'loadAddress': hex(load), 'spanBytes': span,
                           'ancillaryBudgetBytes': ancillary,
                           'oldTextOffset': hex(old_offset), 'textOffset': hex(TEXT_OFFSET)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline', type=Path, required=True)
    parser.add_argument('--output-dir', type=Path, required=True)
    args = parser.parse_args()
    if args.output_dir.exists():
        parser.error('output directory already exists; refusing to overwrite evidence')
    original = args.baseline.read_bytes()
    raw, dtb = extract(original)
    changed, layout = transform(raw, dtb)
    kernel = changed + dtb
    header = bytearray(original[:4096])
    struct.pack_into('<I', header, 8, len(kernel))
    wrapper = bytes(header) + kernel + bytes(ALIGN(len(kernel)) - len(kernel)) + bytes(4096)
    args.output_dir.mkdir(parents=True)
    packager = Path(__file__).resolve().parents[1] / 'package-install.py'
    with tempfile.TemporaryDirectory(dir=args.output_dir) as temp:
        input_path = Path(temp) / 'raw.img'
        input_path.write_bytes(wrapper)
        output = args.output_dir / 'pad2-v12-raw-comparison-avb.img'
        packaged = subprocess.run([sys.executable, str(packager), '--input', str(input_path),
                                  '--reference', str(args.baseline.resolve()), '--output', str(output)],
                                 check=True, text=True, capture_output=True)
    result = output.read_bytes()
    if result[:len(wrapper)] != wrapper or len(result) != len(original):
        raise AssertionError('wrapper changed during AVB packaging')
    report = {'status': 'OFFLINE ONLY: hardware-unqualified comparison; not for installation',
              'changes': ['gzip removed', 'ARM64 text_offset set to native base-relative 0x80000'],
              'baselineSHA256': sha(original), 'imageSHA256': sha(result),
              'baselineDecodedSHA256': sha(raw), 'decodedSHA256': sha(changed),
              'nativeDtbSHA256': sha(dtb), 'imageBytes': len(result), 'kernelBytes': len(kernel),
              'layout': layout, 'firmwareInstructionsAndOsPayloads': 'byte-identical to v10',
              'requiredBeforeDeviceTest': ['fresh full-device reset; no same-session retry',
                  'read and verify active slot', 'native-path and handoff review',
                  'operator present; preserve rollback; no automatic slot change'],
              'limitations': ['conservative ancillary envelope, not a live native memory map',
                  'no measured startup-speed improvement', 'not persistent-install-qualified']}
    (args.output_dir / 'manifest.json').write_text(json.dumps(report, indent=2) + '\n')
    (args.output_dir / 'avb-packaging.txt').write_text(packaged.stdout)
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Build the Android boot v4 container for the OnePlus Pad 2 UEFI Shelf image.

Accepts ANY OnePlus Pad 2 stock Android boot v4 image (any SKU / OxygenOS version):
  - validates the Android boot v4 header and embedded ARM64 Linux kernel header
  - preserves the stock image's os_version and extracts its raw kernel image for
    native OxygenOS handoff
  - builds the PAD2EFI2 payload behind the 8 MiB firmware window (which
    prepare-external-image.py compacts into PAD2EFI3)
  - appends the bootloader DTB and an algorithm-NONE AVB hash footer

Offline only; writes one new file.
"""
import argparse
import gzip
import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

DTB_SHA256 = 'ebea1b5ab79fd8c277d526c88607924408b5b9025010021dae6010c33df364e4'
LINUX_EXTENTS = (77638144, 459729, 40901113, 1096)  # cleared by prepare-external-image.py
PARTITION = 201326592
DEFAULT_OS_VERSION = 0x1C0001A9  # 14.0.0, 2026-09
PROPS = (('com.android.build.boot.os_version', '14'),
         ('com.android.build.boot.fingerprint',
          'qti/pineapple/pineapple:14/UKQ1.231108.001/1789046280169:user/release-keys'),
         ('com.android.build.boot.security_patch', '2026-09-01'))
ALIGN2M = 2 * 1024 * 1024


def extract_stock_android_kernel(stock: bytes) -> tuple[bytes, int]:
    """Validate an Android boot v4 image and return (raw_arm64_kernel, os_version)."""
    if len(stock) < 8192 or stock[:8] != b'ANDROID!':
        raise ValueError('stock boot.img is not a valid Android boot image (missing ANDROID! magic)')
    kernel_size, _ramdisk_size, os_version, _hdr_size = struct.unpack_from('<4I', stock, 8)
    header_version = struct.unpack_from('<I', stock, 40)[0]
    if header_version != 4:
        raise ValueError(f'expected Android boot header v4, got v{header_version}')
    if not (64 <= kernel_size <= 0x4000000) or 4096 + kernel_size > len(stock):
        raise ValueError(f'invalid stock kernel size: {kernel_size}')
    android = stock[4096:4096 + kernel_size]
    if android[56:60] != b'ARM\x64':
        raise ValueError('stock boot.img kernel does not have an uncompressed ARM64 Image header')
    return android, (os_version if os_version else DEFAULT_OS_VERSION)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--stock', type=Path, required=True, help='stock OnePlus Pad 2 boot.img (any SKU/OxygenOS)')
    p.add_argument('--dtb', type=Path, required=True, help='uefi-caihong Resources/DTBs/caihong.dtb')
    p.add_argument('--firmware-shim', type=Path, required=True, help='SILICIUM_UEFI.fd-bootshim')
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    if a.output.exists():
        p.error('output exists')
    stock, dtb, shim = a.stock.read_bytes(), a.dtb.read_bytes(), a.firmware_shim.read_bytes()
    try:
        android, os_version = extract_stock_android_kernel(stock)
    except ValueError as exc:
        p.error(str(exc))
    if hashlib.sha256(dtb).hexdigest() != DTB_SHA256:
        p.error('bootloader DTB identity mismatch')
    if not 0x400000 < len(shim) < 0x800000 or shim[56:60] != b'ARM\x64':
        p.error('unexpected firmware shim')

    parts = [bytes(n) for n in LINUX_EXTENTS] + [android, bytes(ALIGN2M)]
    payload = bytearray(112)
    fields = []
    for data in parts:
        payload += bytes(-len(payload) % ALIGN2M)
        fields += [len(payload), len(data)]
        payload += data
    struct.pack_into('<8s13Q', payload, 0, b'PAD2EFI2', len(payload), *fields)
    kernel = bytearray(shim + bytes(0x800000 - len(shim)) + payload)
    span = (len(kernel) + ALIGN2M - 1) & ~(ALIGN2M - 1)
    struct.pack_into('<Q', kernel, 16, span)
    body = gzip.compress(bytes(kernel), compresslevel=6, mtime=0) + dtb

    header = bytearray(4096)
    header[:8] = b'ANDROID!'
    struct.pack_into('<IIIII', header, 8, len(body), 0, os_version, 1584, 0)
    struct.pack_into('<I', header, 40, 4)
    struct.pack_into('<I', header, 1580, 4096)
    image = bytes(header) + body + bytes(-len(body) % 4096) + bytes(4096)

    avb = Path(__file__).resolve().parents[2] / 'third_party/avbtool.py'
    with tempfile.TemporaryDirectory() as td:
        out = Path(td) / 'boot.img'
        out.write_bytes(image)
        cmd = [sys.executable, '-I', str(avb), 'add_hash_footer', '--image', str(out),
               '--partition_name', 'boot', '--partition_size', str(PARTITION),
               '--algorithm', 'NONE', '--rollback_index', '0',
               '--salt', hashlib.sha256(image).hexdigest()]
        for key, value in PROPS:
            cmd += ['--prop', key + ':' + value]
        subprocess.run(cmd, check=True)
        result = out.read_bytes()
    with a.output.open('xb') as f:
        f.write(result)
    print(a.output, hashlib.sha256(result).hexdigest())


if __name__ == '__main__':
    main()

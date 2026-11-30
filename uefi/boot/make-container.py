#!/usr/bin/env python3
"""Build the boot_b container that prepare-external-image.py packages menu images into.

Replaces ChatGPT's hand-assembled v10 image (pad2-uefi-menu-v10-avb.img, SHA256
d1ff604c...) as the --baseline of build-storage-probe.py. prepare-external-image.py
uses only these parts of it, all reproduced here from stock and pinned inputs:

- the Android boot v4 header (kernel size rewritten later, no ramdisk: ABL uses
  the installed init_boot), OxygenOS 14 / 2026-09 version fields
- the PAD2EFI2 payload layout behind the 8 MiB firmware window: four Linux
  extents (zeroed by the packager; only their recorded sizes fix the layout), the
  stock 1301 boot kernel for the Android route, and a 2 MiB FDT workspace
- the bootloader DTB appended after the gzip stream (uefi-caihong caihong.dtb)
- an algorithm-NONE AVB footer whose properties the packager copies

The firmware shim supplies the BootShim header words the packager checks.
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

STOCK_SHA256 = '6930c8b38959623837855c4a35722666b0c491de0efb15356c298979aba813f8'  # 1301 boot_b
DTB_SHA256 = 'ebea1b5ab79fd8c277d526c88607924408b5b9025010021dae6010c33df364e4'
LINUX_EXTENTS = (77638144, 459729, 40901113, 1096)  # v10 Image, DTB, initrd, command line
PARTITION = 201326592
OS_VERSION = 0x1C0001A9  # 14.0.0, 2026-09
PROPS = (('com.android.build.boot.os_version', '14'),
         ('com.android.build.boot.fingerprint',
          'qti/pineapple/pineapple:14/UKQ1.231108.001/1789046280169:user/release-keys'),
         ('com.android.build.boot.security_patch', '2026-09-01'),
         ('com.android.build.boot.security_patch', '2026-09-01'))
ALIGN2M = 2 * 1024 * 1024


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--stock', type=Path, required=True, help='stock 1301 boot image (backup)')
    p.add_argument('--dtb', type=Path, required=True, help='uefi-caihong Resources/DTBs/caihong.dtb')
    p.add_argument('--firmware-shim', type=Path, required=True, help='SILICIUM_UEFI.fd-bootshim')
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    if a.output.exists():
        p.error('output exists')
    stock, dtb, shim = a.stock.read_bytes(), a.dtb.read_bytes(), a.firmware_shim.read_bytes()
    if hashlib.sha256(stock).hexdigest() != STOCK_SHA256:
        p.error('stock boot image identity mismatch')
    if hashlib.sha256(dtb).hexdigest() != DTB_SHA256:
        p.error('bootloader DTB identity mismatch')
    if not 0x400000 < len(shim) < 0x800000 or shim[56:60] != b'ARM\x64':
        p.error('unexpected firmware shim')

    android = stock[4096:4096 + struct.unpack_from('<I', stock, 8)[0]]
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
    struct.pack_into('<IIIII', header, 8, len(body), 0, OS_VERSION, 1584, 0)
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

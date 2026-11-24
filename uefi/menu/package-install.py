#!/usr/bin/env python3
"""Add the known-working unlocked-device AVB packaging to a RAM boot image.

Offline only: preserves the complete Android v4 image, adds algorithm NONE
metadata with the reference's rollback index/properties, then verifies its hash.
Does not sign an image or alter the device's verification policy.
"""
import argparse
import hashlib
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--input', type=Path, required=True)
    p.add_argument('--reference', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    if a.output.exists():
        p.error('output already exists')
    avb = Path(__file__).resolve().parents[2] / 'third_party/avbtool.py'
    def tool(*args):
        return subprocess.run([sys.executable, '-I', str(avb), *map(str, args)],
                              check=True, capture_output=True, text=True).stdout
    raw = a.input.read_bytes()
    ref = a.reference.read_bytes()
    if raw[:8] != b'ANDROID!' or struct.unpack_from('<I', raw, 40)[0] != 4:
        p.error('expected Android boot header v4')
    if ref[-64:-60] != b'AVBf':
        p.error('reference must have an AVB footer')
    metadata = tool('info_image', '--image', a.reference)
    if not re.search(r'^Algorithm:\s+NONE$', metadata, re.M):
        p.error('reference must use the proven unlocked-device NONE packaging')
    rollback = re.search(r'^Rollback Index:\s+(\d+)$', metadata, re.M)
    if not rollback or int(rollback[1]) != 0:
        p.error('only this device\'s established rollback index zero is supported')
    align = lambda n: (n + 4095) & ~4095
    kernel, ramdisk = struct.unpack_from('<II', raw, 8)
    signature = struct.unpack_from('<I', raw, 1580)[0]
    end = 4096 + align(kernel) + align(ramdisk) + align(signature)
    if end > len(raw) or any(raw[end:]):
        p.error('truncated image or nonzero trailing data; refusing to discard it')
    properties = re.findall(r"^\s*Prop: (.*?) -> '(.*)'$", metadata, re.M)
    with tempfile.TemporaryDirectory() as td:
        image = Path(td) / 'boot.img'
        image.write_bytes(raw[:end])
        args = ['add_hash_footer', '--image', image, '--partition_name', 'boot',
                '--partition_size', len(ref), '--algorithm', 'NONE',
                '--rollback_index', 0, '--salt', hashlib.sha256(raw[:end]).hexdigest()]
        for key, value in properties:
            args += ['--prop', key + ':' + value]
        tool(*args)
        tool('verify_image', '--image', image)
        result = image.read_bytes()
        if result[:end] != raw[:end] or len(result) != len(ref):
            raise RuntimeError('packaging changed boot data or partition size')
        with a.output.open('xb') as out:
            out.write(result)
    print('Preserved boot bytes:', end)
    print('SHA256:', hashlib.sha256(result).hexdigest())
    print(tool('info_image', '--image', a.output))


if __name__ == '__main__':
    main()

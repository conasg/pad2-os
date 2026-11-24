#!/usr/bin/env python3
"""Corrupt only a new FAT test-image copy to test the allocation-health gate.

Creates two directory entries sharing a cluster chain while leaving the clean
shutdown flag untouched. No mount, repair, block device or tablet operation.
"""
import argparse
import importlib.util
import json
from pathlib import Path
import shutil
import struct


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--clean-image', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    a.output.mkdir(parents=True, exist_ok=False)
    spec = importlib.util.spec_from_file_location('health', Path(__file__).with_name('inspect-vfat-image-health.py'))
    h = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(h)
    baseline = h.inspect(a.clean_image, Path('/usr/sbin/fsck.fat'))
    assert baseline['status'] == 'CLEAN'
    target = a.output / 'crosslinked.img'
    shutil.copyfile(a.clean_image, target)
    with target.open('r+b') as f:
        boot = f.read(512)
        sector = struct.unpack_from('<H', boot, 11)[0]
        reserved = struct.unpack_from('<H', boot, 14)[0]
        fats, cluster_sectors = boot[16], boot[13]
        fat_sectors = struct.unpack_from('<I', boot, 36)[0]
        root = struct.unpack_from('<I', boot, 44)[0]
        data = (reserved + fats * fat_sectors) * sector
        cluster_bytes = cluster_sectors * sector

        def chain(cluster):
            seen = set()
            while 2 <= cluster < 0x0ffffff8:
                assert cluster not in seen and len(seen) < 131072
                seen.add(cluster)
                yield cluster
                f.seek(reserved * sector + 4 * cluster)
                cluster = struct.unpack('<I', f.read(4))[0] & 0x0fffffff

        def find(directory, name):
            for c in chain(directory):
                offset = data + (c - 2) * cluster_bytes
                f.seek(offset)
                block = f.read(cluster_bytes)
                for at in range(0, len(block), 32):
                    row = block[at:at+32]
                    if row[0] == 0:
                        raise AssertionError('Directory entry missing: ' + repr(name))
                    if row[0] == 0xe5 or row[11] == 0x0f:
                        continue
                    if row[:11] == name:
                        return offset + at, row
            raise AssertionError('Directory not found')

        def cluster(row):
            return struct.unpack_from('<H', row, 26)[0] | (struct.unpack_from('<H', row, 20)[0] << 16)

        current = root
        for name in (b'NORMAL     ', b'EFI        ', b'PAD2       '):
            _, row = find(current, name)
            assert row[11] & 0x10
            current = cluster(row)
        _, slot0 = find(current, b'BOOT0   BIN')
        pos1, slot1 = find(current, b'BOOT1   BIN')
        assert struct.unpack_from('<I', slot0, 28)[0] == struct.unpack_from('<I', slot1, 28)[0] == 65536
        assert cluster(slot0) != cluster(slot1) and boot[65] == 0
        f.seek(pos1 + 20)
        f.write(slot0[20:22])
        f.seek(pos1 + 26)
        f.write(slot0[26:28])
    result = h.inspect(target, Path('/usr/sbin/fsck.fat'))
    assert result['status'] == 'NEEDS_MAINTENANCE' and not result['health_gate_passed'] and result['input_unchanged']
    with target.open('rb') as f:
        f.seek(65)
        assert f.read(1) == b'\0'
    (a.output / 'result.json').write_text(json.dumps({'status': 'PASS', 'scope': __doc__,
        'clean_flag_still_clear': True, 'allocated_chain_alias_intentionally_created': True,
        'health_gate': result, 'conclusion': 'Clean shutdown flag alone is insufficient; allocation cross-links must also refuse updates'}, indent=2) + '\n')
    print('PASS: clean-flagged but cross-linked FAT image refused without repair')


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Prepare a unit-bound, two-field repair bundle from a saved misc snapshot.

This CLI has no live-device writer. It accepts regular files only and creates
new immutable artifacts. Applying a bundle later requires fresh live identity,
full-partition backup, exclusive access and restored read-only protection.
"""
import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path

spec = importlib.util.spec_from_file_location('boot_request', Path(__file__).with_name('inspect-boot-request.py'))
inspection = importlib.util.module_from_spec(spec)
spec.loader.exec_module(inspection)
KNOWN = {'2803d456a5a5857cf86201f37de103f3f557b08bb4746ec7a2e54616d4b6daaa',
         '97c88b5b41440a30fb42cade610ee9c5d35bd08420904ffd8943fb816ce1a98c'}
BINDING = {'disk_guid': 'b413a3dd-b7f4-9c94-14b9-fc971c01eb66',
           'partition_guid': '8253344f-3e9b-803c-9116-2c2357829cff',
           'partition_name': 'misc', 'partition_number': 3,
           'logical_block_bytes': 4096, 'first_lba': 8200, 'last_lba': 8455,
           'partition_bytes': 1048576,
           'parent_sysfs': '/sys/devices/platform/soc@0/1d84000.ufshc/host0/target0:0:0/0:0:0:0/block/sda'}
sha = lambda b: hashlib.sha256(b).hexdigest()


def repair_bytes(b):
    if len(b) != 4096:
        raise ValueError('a complete saved 4096-byte prefix is required')
    after = bytes(32) + b[32:64] + bytes(768) + b[832:]
    if b == after:
        # No mutation is necessary; leave all unrelated metadata untouched.
        return after, False
    if sha(b) not in KNOWN:
        raise ValueError('preimage is not one of this unit\'s two recorded stale requests')
    inspection.inspect(b, True)
    assert after[32:64] == b[32:64] and after[832:] == b[832:]
    assert inspection.inspect(after)['test_preflight_clear']
    return after, True


def prepare(source, destination):
    before = inspection.read_snapshot(source)
    after, changed = repair_bytes(before)
    report = {'status': 'OFFLINE REPAIR BUNDLE; NOT APPLIED TO DEVICE',
              'device_binding': BINDING, 'before_sha256': sha(before),
              'after_sha256': sha(after), 'changes_needed': changed,
              'write_unit': {'partition_offset': 0, 'bytes': 4096,
                             'cleared_fields': [[0, 32], [64, 832]],
                             'preserved_fields': [[32, 64], [832, 4096]]},
              'changed_byte_offsets': [i for i, (a, b) in enumerate(zip(before, after)) if a != b],
              'application_requirements': [
                  'Fresh GPT CRC/geometry/GUID/physical-UFS identity must match device_binding',
                  'Fresh first4096 bytes must match before_sha256; do not overwrite a different or legitimate request',
                  'Save and fsync a fresh complete 1MiB misc backup before enabling writes',
                  'Require exclusive unmounted partition and initially read-only state',
                  'Write the combined first4096-byte image once, not independent command/arguments writes',
                  'Flush and verify the entire partition against backup with only this prefix replacement',
                  'Restore and independently verify read-only state, including after an error',
                  'Persist result; no automatic retry or rollback write after ambiguous I/O'],
              'power_loss_limit': 'One logical-block write is not a claim of hardware power-loss atomicity; retain backup and re-inspect after interruption',
              'tablet_access': False}
    destination.mkdir(mode=0o700, exist_ok=False)
    directory = os.open(destination, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        for name, data in [('before.bin', before), ('after.bin', after),
                           ('manifest.json', (json.dumps(report, indent=2)+'\n').encode())]:
            fd = os.open(name, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o400, dir_fd=directory)
            try:
                at = 0
                while at < len(data):
                    n = os.write(fd, data[at:])
                    if n <= 0:
                        raise OSError('short artifact write')
                    at += n
                os.fsync(fd)
            finally:
                os.close(fd)
        os.fsync(directory)
        # Commit record written last; reject incomplete bundles on later use.
        fd = os.open('COMPLETE', os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o400, dir_fd=directory)
        try:
            marker = (sha((destination/'manifest.json').read_bytes())+'\n').encode()
            at = 0
            while at < len(marker):
                n = os.write(fd, marker[at:])
                if n <= 0:
                    raise OSError('short completion-marker write')
                at += n
            os.fsync(fd)
        finally:
            os.close(fd)
        os.fsync(directory)
    finally:
        os.close(directory)
    return report


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('snapshot', type=Path)
    p.add_argument('--output-directory', type=Path, required=True)
    a = p.parse_args()
    print(json.dumps(prepare(a.snapshot, a.output_directory), indent=2))

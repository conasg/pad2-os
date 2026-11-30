#!/usr/bin/env python3
"""boot-store-tool --remove and --list path output: safe EFI entry removal."""
import argparse
import importlib.util
import json
from pathlib import Path
import struct
import subprocess
import zlib


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    a.output.mkdir(parents=True, exist_ok=False)
    uefi = Path(__file__).resolve().parent.parent
    sp = importlib.util.spec_from_file_location('entries', uefi / 'boot/managed-entries.py')
    m = importlib.util.module_from_spec(sp)
    sp.loader.exec_module(m)
    exe = a.output / 'writer'
    subprocess.run(['clang', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-g',
                    str(uefi / 'src/storage/boot-store-tool.c'), '-o', str(exe)], check=True)
    slot0, slot1 = a.output / 'slot0', a.output / 'slot1'

    def run(*args, ok=True):
        r = subprocess.run([str(exe), *map(str, args)], text=True, capture_output=True)
        assert (r.returncode == 0) == ok, (args, r.stdout, r.stderr)
        return json.loads(r.stdout) if ok else None

    def records(slot):
        length = struct.unpack_from('<I', slot, 12)[0]
        at, out = 32, []
        while at < 32 + length:
            kind, number, n = struct.unpack_from('<HHI', slot, at)
            out.append((kind, number, slot[at+8:at+8+n]))
            at += 8 + n + (-n) % 4
        return out

    def current():
        s = [slot0.read_bytes(), slot1.read_bytes()]
        return s[run('--inspect', slot0, slot1)['slot']]

    config = {'timeout': 5, 'entries': [
        {'number': 0, 'label': 'Android', 'kind': 'android'},
        {'number': 1, 'label': 'Linux (built-in)', 'kind': 'linux'},
        {'number': 2, 'label': 'Debian 7.3 old', 'kind': 'efi', 'partition': 16, 'start': 100000,
         'size': 1000000, 'guid': '13583fae-a3f9-57f3-a971-76d7154ed8f5',
         'path': '\\EFI\\Linux\\pad2-debian-old.efi'},
        {'number': 3, 'label': 'Debian 7.3 new', 'kind': 'efi', 'partition': 16, 'start': 100000,
         'size': 1000000, 'guid': '13583fae-a3f9-57f3-a971-76d7154ed8f5',
         'path': '\\EFI\\Linux\\pad2-debian-new.efi'},
    ]}
    slot0.write_bytes(m.encode(config, 10))
    slot1.write_bytes(bytes(65536))

    listed = run('--list', slot0, slot1)
    assert listed['order'] == [0, 1, 2, 3]
    by_num = {e['number']: e for e in listed['entries']}
    assert 'path' not in by_num[0] and 'path' not in by_num[1]
    assert by_num[2]['path'] == '\\EFI\\Linux\\pad2-debian-old.efi'
    assert by_num[3]['path'] == '\\EFI\\Linux\\pad2-debian-new.efi'
    old_records = records(current())

    # Remove entry 2: alternates to slot 1, bumps generation, preserves every other record byte-for-byte.
    after = run('--remove', slot0, slot1, 2)
    assert after['slot'] == 1 and after['generation'] == 11 and after['order'] == [0, 1, 3]
    assert [e['number'] for e in after['entries']] == [0, 1, 3]
    new_records = records(current())
    assert [r for r in new_records if r[0] != 1] == [r for r in old_records if r[0] != 1 and not (r[0] == 4 and r[1] == 2)]
    assert [r for r in new_records if r[0] == 1] == [(1, 0, struct.pack('<3H', 0, 1, 3))]
    assert slot0.read_bytes() == m.encode(config, 10)

    # Removing platform Android (0), built-in Linux (1), already-removed (2), or invalid numbers must fail cleanly.
    snap = (slot0.read_bytes(), slot1.read_bytes())
    for bad in ('0', '1', '2', '99', '65536', '-1', 'abc', ''):
        run('--remove', slot0, slot1, bad, ok=False)
    assert (slot0.read_bytes(), slot1.read_bytes()) == snap

    # Removing the remaining EFI entry (3) works and alternates back to slot 0.
    after2 = run('--remove', slot0, slot1, 3)
    assert after2['slot'] == 0 and after2['generation'] == 12 and after2['order'] == [0, 1]

    # Store with only ONE EFI entry refuses removing the last entry.
    only_one = {'timeout': 5, 'entries': [
        {'number': 4, 'label': 'Only', 'kind': 'efi', 'partition': 16, 'start': 100000,
         'size': 1000000, 'guid': '13583fae-a3f9-57f3-a971-76d7154ed8f5',
         'path': '\\EFI\\Linux\\only.efi'},
    ]}
    slot0.write_bytes(m.encode(only_one, 1))
    slot1.write_bytes(bytes(65536))
    run('--remove', slot0, slot1, 4, ok=False)

    # Pending BootNext must refuse --remove.
    items = records(m.encode(config, 3)) + [(2, 0, struct.pack('<H', 1))]
    payload = b''.join(m.tlv(k, n, d) for k, n, d in items)
    head = struct.pack('<8sIIQI', b'PAD2BST1', 1, len(payload), 3, zlib.crc32(payload))
    hc = zlib.crc32(head)
    footer = struct.pack('<8sQII', b'PD2DONE1', 3, hc, zlib.crc32(payload))
    footer += struct.pack('<I', zlib.crc32(footer))
    slot0.write_bytes(head + struct.pack('<I', hc) + payload + bytes(61440 - 32 - len(payload)) +
                      footer + bytes(4096 - len(footer)))
    slot1.write_bytes(bytes(65536))
    run('--remove', slot0, slot1, 2, ok=False)

    print('PASS: --remove safely prunes EFI entries, preserves platform/opaque records, exposes paths in --list')


if __name__ == '__main__':
    main()

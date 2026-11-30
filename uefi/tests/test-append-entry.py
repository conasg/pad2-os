#!/usr/bin/env python3
"""Actual registry writer append tests; preserve default and opaque options."""
import argparse
import copy
import fcntl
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
    subprocess.run(['clang', '-fsanitize=address,undefined', '-g',
                    str(uefi / 'src/storage/boot-store-tool.c'), '-o', str(exe)], check=True)
    config = {'timeout': 5, 'entries': [{'number': 0, 'label': 'Android', 'kind': 'android'},
                                       {'number': 1, 'label': 'Linux', 'kind': 'linux'}]}
    entry = {'number': 8, 'label': 'Linux 7.3 test', 'kind': 'efi', 'partition': 16, 'start': 100000,
             'size': 1000000, 'guid': '13583fae-a3f9-57f3-a971-76d7154ed8f5', 'path': '\\EFI\\Linux\\test-7.3.efi'}

    def records(slot):
        length = struct.unpack_from('<I', slot, 12)[0]
        at, result = 32, []
        while at < 32 + length:
            kind, number, n = struct.unpack_from('<HHI', slot, at)
            result.append((kind, number, slot[at+8:at+8+n]))
            at += 8 + n + (-n) % 4
        return result

    def option(e):
        return next(data for kind, _, data in records(m.encode({'entries': [e]}, 1)) if kind == 4)

    def make_slot(items, generation=7):
        payload = b''.join(m.tlv(kind, n, data) for kind, n, data in items)
        pc = zlib.crc32(payload)
        head = struct.pack('<8sIIQI', b'PAD2BST1', 1, len(payload), generation, pc)
        hc = zlib.crc32(head)
        footer = struct.pack('<8sQII', b'PD2DONE1', generation, hc, pc)
        footer += struct.pack('<I', zlib.crc32(footer))
        return head + struct.pack('<I', hc) + payload + bytes(61440-32-len(payload)) + footer + bytes(4096-len(footer))

    def run(*args, ok=True):
        r = subprocess.run([str(exe), *map(str, args)], text=True, capture_output=True)
        assert (r.returncode == 0) == ok, (args, r.stdout, r.stderr)
        return json.loads(r.stdout) if ok else None

    slot0, slot1, new = (a.output / n for n in ('slot0', 'slot1', 'option'))

    def reset(c=config):
        slot0.write_bytes(m.encode(c, 7))
        slot1.write_bytes(bytes(65536))
        new.write_bytes(option(entry))

    cases = []
    reset()
    old = slot0.read_bytes()
    r = run('--append', slot0, slot1, new)
    assert r == {'slot': 1, 'generation': 8, 'timeout': 5, 'order': [0, 1, 2], 'appended_number': 2, 'already_present': False}
    assert slot0.read_bytes() == old
    before = records(old)
    after = records(slot1.read_bytes())
    assert [x for x in before if x[0] != 1] == [x for x in after if x[0] != 1][:-1]
    cases.append('appends last; preserves default, timeout, raw options and old slot')
    stable = (slot0.read_bytes(), slot1.read_bytes())
    r = run('--append', slot0, slot1, new)
    assert r['generation'] == 8 and r['already_present'] and r['appended_number'] == 2
    assert (slot0.read_bytes(), slot1.read_bytes()) == stable
    cases.append('idempotent retry performs no slot write')
    changed = dict(entry, label='Different label')
    new.write_bytes(option(changed))
    run('--append', slot0, slot1, new, ok=False)
    assert (slot0.read_bytes(), slot1.read_bytes()) == stable
    cases.append('same device path with different option refused')
    reset()
    with slot0.open('rb') as f:
        fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
        run('--append', slot0, slot1, new, ok=False)
    assert not any(slot1.read_bytes())
    cases.append('cooperating writer lock enforced')
    for label, data in [('truncated', b'bad'), ('inactive', struct.pack('<I', 0) + option(entry)[4:]),
                        ('application category', struct.pack('<I', 0x101) + option(entry)[4:])]:
        reset()
        new.write_bytes(data)
        run('--append', slot0, slot1, new, ok=False)
        assert not any(slot1.read_bytes())
        cases.append(label + ' refused without write')
    full = copy.deepcopy(config)
    full['entries'] += [dict(entry, number=n, path='\\EFI\\Linux\\old-' + str(n) + '.efi') for n in range(2, 32)]
    reset(full)
    run('--append', slot0, slot1, new, ok=False)
    assert not any(slot1.read_bytes())
    cases.append('full registry refused; no pruning of older choices')
    reset()
    slot1.write_bytes(bytes([1]) * 65536)
    r = run('--append', slot0, slot1, new)
    assert r['generation'] == 8 and r['order'][:2] == [0, 1]
    cases.append('corrupt inactive slot repaired while valid slot survives')
    # Read/append happens under lock, so a newer user timeout/default must win.
    latest = copy.deepcopy(config)
    latest['timeout'] = 11
    latest['entries'].reverse()
    reset(latest)
    r = run('--append', slot0, slot1, new)
    assert r['timeout'] == 11 and r['order'] == [1, 0, 2]
    cases.append('latest settings preserved rather than stale planning snapshot')
    reset()
    items = records(slot0.read_bytes())
    items[0] = (1, 0, struct.pack('<HHH', 0, 1, 2))
    slot0.write_bytes(make_slot(items))
    r = run('--append', slot0, slot1, new)
    assert r['appended_number'] == 3 and r['order'] == [0, 1, 3]
    raw_order = next(data for kind, _, data in records(slot1.read_bytes()) if kind == 1)
    assert struct.unpack('<HHHH', raw_order) == (0, 1, 2, 3)
    cases.append('missing BootOrder references preserved and not reused as new number')
    reset()
    items = records(slot0.read_bytes())
    old_opaque = bytearray(option(dict(entry, path='\\EFI\\Other\\vendor.efi')))
    struct.pack_into('<I', old_opaque, 0, 0)  # Inactive option, absent from BootOrder.
    old_opaque += b'\xff\x00\xfe\x7f\x00raw optional data'
    items.append((4, 99, bytes(old_opaque)))
    slot0.write_bytes(make_slot(items))
    run('--append', slot0, slot1, new)
    assert next(data for kind, number, data in records(slot1.read_bytes()) if kind == 4 and number == 99) == old_opaque
    cases.append('inactive/unordered vendor option and binary optional data preserved')
    for label, edit in [
        ('full BootOrder with only two options', lambda rows: [(1, 0, struct.pack('<'+'H'*32, *range(32)))] + rows[1:]),
        ('BootNext unsupported', lambda rows: rows + [(2, 0, b'\x01\x00')]),
        ('timeout outside firmware range', lambda rows: [(k, n, b'\x3d\x00' if k == 3 else d) for k, n, d in rows]),
        ('no usable existing default', lambda rows: [(k, n, struct.pack('<I', 0) + d[4:] if k == 4 else d) for k, n, d in rows]),
    ]:
        reset()
        slot0.write_bytes(make_slot(edit(records(slot0.read_bytes()))))
        before = (slot0.read_bytes(), slot1.read_bytes())
        run('--append', slot0, slot1, new, ok=False)
        assert (slot0.read_bytes(), slot1.read_bytes()) == before
        cases.append(label + ' refused without write')
    reset()
    slot0.write_bytes(make_slot(records(slot0.read_bytes()), 2**64-1))
    before = (slot0.read_bytes(), slot1.read_bytes())
    run('--append', slot0, slot1, new, ok=False)
    assert (slot0.read_bytes(), slot1.read_bytes()) == before
    cases.append('generation exhaustion refused without wrap or write')
    reset()
    other = copy.deepcopy(config)
    other['timeout'] = 12
    slot1.write_bytes(m.encode(other, 7))
    before = (slot0.read_bytes(), slot1.read_bytes())
    run('--append', slot0, slot1, new, ok=False)
    assert (slot0.read_bytes(), slot1.read_bytes()) == before
    cases.append('equal-generation conflict refused without choosing arbitrarily')
    (a.output / 'result.json').write_text(json.dumps({'status': 'PASS', 'cases': cases,
        'scope': 'Actual C writer on ordinary host files with ASan/UBSan; no ESP, firmware, device, or power-loss guarantee'}, indent=2) + '\n')
    print('PASS: ' + str(len(cases)) + ' actual-writer append scenarios')


if __name__ == '__main__':
    main()

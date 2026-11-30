#!/usr/bin/env python3
"""boot-store-tool --default: changes only BootOrder, alternates slots, refuses bad requests."""
import argparse
import importlib.util
import json
from pathlib import Path
import struct
import subprocess


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--real', type=Path, nargs=2, metavar=('BOOT0', 'BOOT1'),
                   help='also exercise a copy of a real store')
    a = p.parse_args()
    a.output.mkdir(parents=True, exist_ok=False)
    uefi = Path(__file__).resolve().parent.parent
    sp = importlib.util.spec_from_file_location('entries', uefi / 'boot/managed-entries.py')
    m = importlib.util.module_from_spec(sp)
    sp.loader.exec_module(m)
    exe = a.output / 'writer'
    subprocess.run(['clang', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-g',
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

    config = {'timeout': 7, 'entries': [
        {'number': 0, 'label': 'Android', 'kind': 'android'},
        {'number': 1, 'label': 'Linux (built-in)', 'kind': 'linux'},
        {'number': 5, 'label': 'Debian 7.3', 'kind': 'efi', 'partition': 16, 'start': 100000,
         'size': 1000000, 'guid': '13583fae-a3f9-57f3-a971-76d7154ed8f5', 'path': '\\EFI\\Linux\\debian.efi'}]}
    slot0.write_bytes(m.encode(config, 7))
    slot1.write_bytes(bytes(65536))

    before = run('--list', slot0, slot1)
    assert 'entries' not in run('--inspect', slot0, slot1)
    assert before['order'] == [0, 1, 5] and before['timeout'] == 7
    assert [(e['number'], e['kind'], e['label']) for e in before['entries']] == \
        [(0, 'android', 'Android'), (1, 'linux', 'Linux (built-in)'), (5, 'efi', 'Debian 7.3')]
    old = records(current())

    # Move the last entry to the front: new generation in the other slot, only the order record differs.
    after = run('--default', slot0, slot1, 5)
    assert after['order'] == [5, 0, 1] and after['slot'] == 1 and after['generation'] == 8
    new = records(current())
    assert [r for r in new if r[0] != 1] == [r for r in old if r[0] != 1]
    assert [r for r in new if r[0] == 1] == [(1, 0, struct.pack('<3H', 5, 0, 1))]
    # The previous generation is left intact in its slot for recovery.
    assert slot0.read_bytes() == m.encode(config, 7)

    # Already the default: success, no write.
    snap = (slot0.read_bytes(), slot1.read_bytes())
    assert run('--default', slot0, slot1, 5)['generation'] == 8
    assert (slot0.read_bytes(), slot1.read_bytes()) == snap

    # Back to Android: generation 9 lands in slot 0, overwriting only the older generation.
    back = run('--default', slot0, slot1, 0)
    assert back['order'] == [0, 5, 1] and back['slot'] == 0 and back['generation'] == 9
    assert slot1.read_bytes() == snap[1]

    # Refusals leave both slots untouched.
    snap = (slot0.read_bytes(), slot1.read_bytes())
    for bad in ('2', '65536', '-1', 'x', '', '0x5'):
        run('--default', slot0, slot1, bad, ok=False)
    assert (slot0.read_bytes(), slot1.read_bytes()) == snap

    # A pending BootNext is refused (the menu cannot consume one).
    items = records(m.encode(config, 3)) + [(2, 0, struct.pack('<H', 1))]
    payload = b''.join(m.tlv(k, n, d) for k, n, d in items)
    import zlib
    head = struct.pack('<8sIIQI', b'PAD2BST1', 1, len(payload), 3, zlib.crc32(payload))
    hc = zlib.crc32(head)
    footer = struct.pack('<8sQII', b'PD2DONE1', 3, hc, zlib.crc32(payload))
    footer += struct.pack('<I', zlib.crc32(footer))
    slot0.write_bytes(head + struct.pack('<I', hc) + payload + bytes(61440-32-len(payload)) +
                      footer + bytes(4096-len(footer)))
    slot1.write_bytes(bytes(65536))
    run('--default', slot0, slot1, 1, ok=False)

    if a.real:
        slot0.write_bytes(a.real[0].read_bytes())
        slot1.write_bytes(a.real[1].read_bytes())
        real = run('--list', slot0, slot1)
        print('real store:', json.dumps(real['entries']))
        for e in reversed(real['entries']):
            got = run('--default', slot0, slot1, e['number'])
            assert got['order'][0] == e['number']
        assert run('--inspect', slot0, slot1)['order'][0] == real['entries'][0]['number']

    print('PASS: --default reorders only BootOrder, alternates slots, is idempotent, refuses 7 bad requests')


if __name__ == '__main__':
    main()

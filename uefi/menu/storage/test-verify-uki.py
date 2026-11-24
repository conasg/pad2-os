#!/usr/bin/env python3
"""Fault injection against a real standard-tool-built UKI, not a fake PE fixture."""
import argparse
import importlib.util
import json
from pathlib import Path
import struct


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('build', type=Path)
    a = p.parse_args()
    spec = importlib.util.spec_from_file_location('verify_uki', Path(__file__).with_name('verify-uki.py'))
    v = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(v)
    image = (a.build / 'PAD2-UKI-OFFLINE.efi').read_bytes()
    inputs = a.build / 'inputs'
    release = json.loads((a.build / 'verification.json').read_text())['command']
    release = next(x.split('=', 1)[1] for x in release if x.startswith('--uname='))
    expected = {name: (inputs / file).read_bytes() for name, file in {
        '.linux': 'Image.efi', '.initrd': 'initrd.gz', '.dtb': 'pad2.dtb',
        '.cmdline': 'cmdline.utf8', '.osrel': 'os-release'}.items()}
    expected['.uname'] = release.encode()
    v.verify(image, expected)
    pe, = struct.unpack_from('<I', image, 60)
    count, = struct.unpack_from('<H', image, pe + 6)
    opt = pe + 24
    size, = struct.unpack_from('<H', image, pe + 20)
    table = opt + size
    offsets = {image[table + i*40:table + i*40 + 8].rstrip(b'\0').decode(): table + i*40 for i in range(count)}
    cases = []

    def reject(label, mutate):
        data = bytearray(image)
        mutate(data)
        try:
            v.verify(data, expected)
        except (ValueError, UnicodeDecodeError) as error:
            cases.append({'case': label, 'result': 'rejected', 'reason': str(error)})
            return
        raise AssertionError('Accepted invalid image: ' + label)

    def field(offset, value, fmt='<I'):
        return lambda data: struct.pack_into(fmt, data, offset, value)

    reject('wrong architecture', field(pe + 4, 0x8664, '<H'))
    reject('wrong subsystem', field(opt + 68, 3, '<H'))
    reject('bad DOS header', lambda data: data.__setitem__(0, 0))
    reject('bad PE offset', field(60, len(image)))
    reject('too many sections', field(pe + 6, 97, '<H'))
    reject('nonexecutable entry', field(opt + 16, 0))
    reject('raw extent outside file', field(offsets['.linux'] + 20, len(image)))
    reject('virtual extent outside image', field(offsets['.linux'] + 12, 0xfffff000))
    reject('payload virtual extent exceeds raw', field(offsets['.linux'] + 8, len(image)))
    reject('raw overlap', field(offsets['.initrd'] + 20, struct.unpack_from('<I', image, offsets['.linux'] + 20)[0]))
    reject('virtual overlap', field(offsets['.initrd'] + 12, struct.unpack_from('<I', image, offsets['.linux'] + 12)[0]))
    reject('duplicate name', lambda data: data.__setitem__(slice(offsets['.uname'], offsets['.uname'] + 8), b'.osrel\0\0'))
    reject('missing device tree', lambda data: data.__setitem__(slice(offsets['.dtb'], offsets['.dtb'] + 8), b'.other\0\0'))
    for name in expected:
        raw, = struct.unpack_from('<I', image, offsets[name] + 20)
        reject('corrupt ' + name, lambda data, raw=raw: data.__setitem__(raw, data[raw] ^ 1))
    reject('truncated image', lambda data: data.__delitem__(slice(len(data) // 2, None)))
    report = {'status': 'PASS', 'positive_cases': 1, 'negative_cases': cases,
              'scope': 'Real UKI structural/content rejection; not hardware, signature, or power-loss qualification'}
    (a.build / 'fault-injection.json').write_text(json.dumps(report, indent=2) + '\n')
    print('PASS: valid UKI accepted; ' + str(len(cases)) + ' mutated images rejected')


if __name__ == '__main__':
    main()

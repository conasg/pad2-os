#!/usr/bin/env python3
"""Decode pinned native PMIC exit tables. No device access or writes."""
import argparse
import collections
import hashlib
import json
import struct
from pathlib import Path

PIN = '238e16de6b8e2df0e91a95a0f9f69512324de09e66a7aa8908de823ea1b0f45f'


def audit(b):
    assert hashlib.sha256(b).hexdigest() == PIN
    config = {}
    for at, count in ((0x38358, 39), (0x38fa0, 2), (0x3a720, 2)):
        for i in range(count):
            index, padding, pointer = struct.unpack_from('<IIQ', b, at + 16*i)
            assert padding == 0 and index < 80 and pointer < len(b)
            config[index] = pointer
    assert (config[44], config[45], config[63], config[64]) == (0x38fc0, 0x3a718, 0x38f68, 0x38f98)
    count = struct.unpack_from('<I', b, config[45])[0]
    assert count == 747
    descriptors = struct.unpack_from('<'+'Q'*count, b, config[44])
    irq, skipped = [], collections.Counter()
    for index, word in enumerate(descriptors):
        bus, slave, peripheral = word & 15, (word >> 4) & 15, word & 0xff00
        if word & 0x100010000 != 0x100010000:
            skipped['native eligibility bits absent'] += 1
        elif slave == 14:
            skipped['native excluded slave14'] += 1
        elif peripheral == 0x800:
            skipped['native excluded PBS peripheral'] += 1
        else:
            irq.append({'descriptorIndex': index, 'descriptor': f'{word:016x}',
                        'bus': bus, 'slave': slave, 'peripheral': peripheral,
                        'writes': [{'address': peripheral+0x16, 'value': 255},
                                   {'address': peripheral+0x14, 'value': 255}]})
    assert len(irq) == 72
    groups = []
    for i in range(struct.unpack_from('<I', b, config[64])[0]):
        ptr, offset, count = struct.unpack_from('<QII', b, config[63]+i*16)
        assert offset in (0xd1, 0xd2, 0xd3) and ptr+count*4 <= len(b)
        words = struct.unpack_from('<'+'I'*count, b, ptr)
        groups.append({'offset': offset, 'count': count,
                       'scope': 'separate native exit settings; eligibility also depends on live channel ownership and PMIC mapping',
                       'entries': [{'encoded': f'{w:08x}', 'bus': (w>>8)&15,
                                    'slave': (w>>12)&15, 'address': ((w<<8)+offset)&65535,
                                    'value': (w>>18)&3} for w in words]})
    assert [g['count'] for g in groups] == [596, 16, 3]
    addresses = [w['address'] for x in irq for w in x['writes']]
    assert all(a & 255 in (0x14, 0x16) for a in addresses)
    return {'status': 'PASS', 'imageSHA256': PIN, 'descriptorCount': len(descriptors),
            'descriptorTableSHA256': hashlib.sha256(b[config[44]:config[44]+len(descriptors)*8]).hexdigest(),
            'eligibleIrqPeripherals': len(irq), 'irqWriteCount': len(addresses),
            'excluded': dict(skipped), 'irq': irq, 'separateExitSettings': groups,
            'limits': ['Static table decode, not a live ownership inventory',
                       'Runtime device-tree access overrides must be checked before using a static plan',
                       'None of these IRQ writes configure PS_HOLD reset type or USB power-on triggers',
                       'Native cleanup equivalence does not establish the cause of cable wake']}


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('binary', type=Path)
    a = p.parse_args()
    print(json.dumps(audit(a.binary.read_bytes()), indent=2))

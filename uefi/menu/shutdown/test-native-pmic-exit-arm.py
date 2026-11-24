#!/usr/bin/env python3
"""Replay native PMIC exit interrupt cleanup with modeled channel metadata/SPMI.

Runs original cleanup, write wrapper and selected stub instructions. Does not
enumerate live PMIC channels or establish that any interrupt caused USB wake.
"""
import argparse
import hashlib
import json
import struct
from pathlib import Path
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm64_const import *

PINS = {'original': '238e16de6b8e2df0e91a95a0f9f69512324de09e66a7aa8908de823ea1b0f45f',
        'selected': '15e5ce5943bf55b6780b992687fd94d3677b62ba724ce5c9347b0f65082b498f'}


def run(blob, base, variant, mode):
    u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    u.mem_map(base, 0x100000)
    u.mem_write(base, blob)
    table, entries, write, end = [base + n for n in (0x60000, 0x70000, 0x62000, 0x62004)]
    q = lambda a, n: u.mem_write(a, struct.pack('<Q', n))
    q(base + 0x3ea30, table)
    q(table + 16, write)
    peripheral = 0x800 if mode == 'skip-pbs' else 0x1300
    slave = 14 if mode == 'skip-slave' else 0
    count = 747 if mode == 'native-table' else 1
    if mode == 'native-table':
        u.mem_write(entries, blob[0x38fc0:0x38fc0+747*8])
    else:
        q(entries, 0x100010000 | peripheral | (slave << 4))
    u.mem_write(base + 0x3d9dd, bytes([0 if mode == 'not-ready' else 1]))
    u.mem_write(base + 0x3d9dc, b'\0')
    for at in (write, end):
        u.mem_write(at, b'\xc0\x03\x5f\xd6')
    writes = []

    def ret(value=0):
        u.reg_write(UC_ARM64_REG_X0, value)
        u.reg_write(UC_ARM64_REG_PC, u.reg_read(UC_ARM64_REG_LR))

    def hook(_, pc, size, unused):
        if pc == end:
            u.emu_stop()
        elif pc == base + 0x18768:
            q(u.reg_read(UC_ARM64_REG_X0), entries)
            u.mem_write(u.reg_read(UC_ARM64_REG_X1), struct.pack('<I', count))
            ret()
        elif pc == base + 0xfa40:
            ret()  # Separate final channel bookkeeping.
        elif pc == write:
            args = [u.reg_read(UC_ARM64_REG_X0 + i) for i in range(7)]
            assert args[0] == table and args[3] == 1 and args[6] == 1
            if mode != 'native-table':
                assert args[1:3] == [0, slave]
            record = {'address': args[4], 'byte': u.mem_read(args[5], 1)[0]}
            if mode == 'native-table':
                record.update(bus=args[1], slave=args[2])
            writes.append(record)
            ret(7 if mode == 'transport-error' else 0)

    u.hook_add(UC_HOOK_CODE, hook)
    u.reg_write(UC_ARM64_REG_SP, base + 0x90000)
    u.reg_write(UC_ARM64_REG_LR, end)
    u.emu_start(base + 0x19b5c, end + 4, count=500000)
    assert u.reg_read(UC_ARM64_REG_PC) == end
    status = u.reg_read(UC_ARM64_REG_X0)
    if mode == 'native-table':
        expected = []
        for word in struct.unpack_from('<747Q', blob, 0x38fc0):
            if word & 0x100010000 == 0x100010000 and (word >> 4) & 15 != 14 and word & 0xff00 != 0x800:
                for offset in (0x16, 0x14):
                    expected.append({'address': (word & 0xff00)+offset, 'byte': 255,
                                     'bus': word & 15, 'slave': (word >> 4) & 15})
        assert len(expected) == 144 and status == 0
        assert writes == (expected if variant == 'original' else [])
    elif mode in ('skip-pbs', 'skip-slave'):
        assert not writes and status == 0
    elif mode == 'not-ready':
        assert not writes and status == 128
    elif variant == 'original':
        assert writes == [{'address': 0x1316, 'byte': 255}, {'address': 0x1314, 'byte': 255}]
        assert status == (128 if mode == 'transport-error' else 0)
    else:
        assert not writes and status == 0  # Selected wrapper silently omits both writes.
    return {'base': hex(base), 'variant': variant, 'mode': mode, 'status': status, 'writes': writes}


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('directory', type=Path)
    a = p.parse_args()
    rows = []
    for variant, filename in [('original', 'PmicDxeLa.efi'), ('selected', 'PmicDxeLa.patched.efi')]:
        blob = (a.directory / filename).read_bytes()
        assert hashlib.sha256(blob).hexdigest() == PINS[variant]
        rows += [run(blob, base, variant, mode) for base in (0x40000000, 0x140000000)
                 for mode in ('ok', 'transport-error', 'not-ready', 'skip-pbs', 'skip-slave', 'native-table')]
    print(json.dumps({'status': 'PASS', 'scope': __doc__, 'pins': PINS, 'results': rows}, indent=2))

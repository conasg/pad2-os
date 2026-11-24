#!/usr/bin/env python3
"""Execute the pinned native reset dispatcher and memory-map/exit instructions.

Boot Services, allocation, the power-cycle variable helper and final secure
monitor are modeled. No device access and no claim about wake-up behaviour.
"""
import argparse
import hashlib
import json
import struct
from pathlib import Path
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE, UC_HOOK_MEM_INVALID
from unicorn.arm64_const import *

PIN = 'a865e72a6162fa4525ffcc7ee8f35d1bc9ee629ee0aff8a7dd7f11f58c4d7ad5'
ERR = 1 << 63


def run(blob, base, mode):
    u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    u.mem_map(base, 0x40000)
    u.mem_write(base, blob)
    bs, getmap, exitbs, end, buf = [base + x for x in (0x11000, 0x12000, 0x12004, 0x12008, 0x14000)]
    q = lambda a, x: u.mem_write(a, struct.pack('<Q', x))
    word = lambda a: struct.unpack('<Q', u.mem_read(a, 8))[0]
    for at in (getmap, exitbs, end):
        u.mem_write(at, b'\xc0\x03\x5f\xd6')
    q(base + 0x71c0, bs)
    q(base + 0x71b0, base + 0x10100)
    q(bs + 7 * 8, getmap)
    q(bs + 29 * 8, exitbs)
    u.mem_write(base + 0x71cc, bytes([1 if mode == 'early-gate' else 0]))
    events = []
    counts = {'map': 0, 'exit': 0, 'allocate': 0, 'free': 0}

    def ret(value=0):
        u.reg_write(UC_ARM64_REG_X0, value)
        u.reg_write(UC_ARM64_REG_PC, u.reg_read(UC_ARM64_REG_LR))

    def hook(_, pc, size, unused):
        if pc == end:
            events.append('returned')
            u.emu_stop()
        elif pc in (base + 0x2774, base + 0x4190):
            # Unrelated native power-cycle EFI variable operation.
            ret()
        elif pc == base + 0x4750:
            counts['allocate'] += 1
            ret(buf)
        elif pc == base + 0x475c:
            counts['free'] += 1
            ret()
        elif pc == getmap:
            counts['map'] += 1
            if counts['map'] > 40:
                events.append('test-budget-stop')
                u.emu_stop()
                return
            ptr = u.reg_read(UC_ARM64_REG_X1)
            q(u.reg_read(UC_ARM64_REG_X0), 0x300)
            if mode == 'map-error':
                ret(ERR | 7)
            elif not ptr:
                ret(0 if mode == 'empty-success-probe' else ERR | 5)
            else:
                assert ptr == buf
                q(u.reg_read(UC_ARM64_REG_X2), 0x42)
                q(u.reg_read(UC_ARM64_REG_X3), 48)
                u.mem_write(u.reg_read(UC_ARM64_REG_X4), struct.pack('<I', 1))
                ret()
        elif pc == exitbs:
            counts['exit'] += 1
            assert u.reg_read(UC_ARM64_REG_X0) == base + 0x10100
            assert u.reg_read(UC_ARM64_REG_X1) == 0x42
            failed = mode == 'exit-never' or (mode == 'exit-once' and counts['exit'] == 1)
            events.append('exit-failed' if failed else 'exit-success')
            ret(ERR | 2 if failed else 0)
        elif pc == base + 0x2ccc:
            assert u.reg_read(UC_ARM64_REG_X0) == 0x84000008
            events.append('system-off')
            u.emu_stop()  # Never execute SMC in this replay.

    fault=[]
    def invalid(_, access, address, size, value, unused):
        fault.append((mode, hex(u.reg_read(UC_ARM64_REG_PC)), hex(address), access))
        return False
    u.hook_add(UC_HOOK_MEM_INVALID, invalid)
    u.hook_add(UC_HOOK_CODE, hook)
    u.reg_write(UC_ARM64_REG_SP, base + 0x30000)
    u.reg_write(UC_ARM64_REG_LR, end)
    for reg, value in ((UC_ARM64_REG_X0, 2), (UC_ARM64_REG_X1, 0), (UC_ARM64_REG_X2, 0), (UC_ARM64_REG_X3, 0)):
        u.reg_write(reg, value)
    try:
        u.emu_start(base + 0x28ec, end + 4, count=100000)
    except Exception as e:
        raise AssertionError((mode, fault, events, counts, hex(u.reg_read(UC_ARM64_REG_PC)))) from e
    assert events
    if mode in ('ok', 'exit-once'):
        assert events[-2:] == ['exit-success', 'system-off']
        assert counts['exit'] == (2 if mode == 'exit-once' else 1)
    elif mode in ('map-error', 'exit-never'):
        assert events[-1] == 'test-budget-stop' and 'system-off' not in events
    elif mode == 'empty-success-probe':
        assert events == ['system-off'] and not counts['exit']
    else:
        assert events == ['returned'] and not counts['map']
    return {'base': hex(base), 'mode': mode, 'events': events, **counts}


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('binary', type=Path)
    a = p.parse_args()
    blob = a.binary.read_bytes()
    assert hashlib.sha256(blob).hexdigest() == PIN
    results = [run(blob, base, mode) for base in (0x40000000, 0x140000000)
               for mode in ('ok', 'exit-once', 'map-error', 'exit-never', 'empty-success-probe', 'early-gate')]
    print(json.dumps({'status': 'PASS', 'scope': __doc__, 'binarySHA256': PIN, 'results': results}, indent=2))

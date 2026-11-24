#!/usr/bin/env python3
"""Replay retained GLink FIFO acquisition and public polling, with modeled SMEM.

Executes the original ARM instructions. This proves control flow, not the
tablet's FIFO contents or remote subsystem state. Never accesses hardware.
"""
import argparse
import hashlib
import json
import struct
from pathlib import Path
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm64_const import *

p = argparse.ArgumentParser()
p.add_argument('image', type=Path)
p.add_argument('--observer-dir', type=Path)
a = p.parse_args()
image = a.image.read_bytes()
assert hashlib.sha256(image).hexdigest() == 'f8f9778affcfbadf0fcd7e279eda5e949064e73e0bc88b55ec10ffb5eab5cb72'
symbols = None
if a.observer_dir:
    symbols = json.loads((a.observer_dir / 'channel-report.json').read_text())['symbols']
    image = (a.observer_dir / 'GLinkDxe.shutdown-only.efi').read_bytes()
results = []
for base in (0x40000000, 0x80000000):
    for case in ('missing-fifo', 'lookup-error', 'zero-size', 'peer-read-nonzero', 'ready-empty', 'invalid-rx-write'):
        u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        u.mem_map(base, 0x80000)
        u.mem_write(base, image)
        def q(off, value):
            u.mem_write(base + off, struct.pack('<Q', value))
        def w(off, value):
            u.mem_write(base + off, struct.pack('<I', value))
        def readw(off):
            return struct.unpack('<I', u.mem_read(base + off, 4))[0]
        def ret(value=0):
            u.reg_write(UC_ARM64_REG_X0, value)
            u.reg_write(UC_ARM64_REG_PC, u.reg_read(UC_ARM64_REG_LR))
        ctx, cfg, core, indices = 0x40000, 0x41000, 0x42000, 0x43000
        q(ctx + 160, base + core)
        q(ctx + 168, base + 0x44000)
        q(ctx + 208, base + cfg)
        q(ctx + 232, base + indices)
        q(ctx + 240, base + indices + 8)
        q(ctx + 136, base + (symbols['gl_observe_fifo_poll'] if symbols else 0x6078))
        w(cfg + 8, 2)
        w(indices, 8 if case == 'peer-read-nonzero' else 0)
        w(indices + 12, 3 if case == 'invalid-rx-write' else 0)
        q(0xd5d0, base + 0x45000)
        q(0x45000 + 32, base + 0x60000)
        q(0x44000, base + 0x60004)
        # A valid registration handle; native lookup is isolated from FIFO test.
        q(0x46000 + 8, base + 0x47000)
        q(0x46000 + 16, base + 0x47010)
        seen = {'smem_get': 0, 'link_start': 0, 'inner_results': []}
        def hook(uc, pc, size, unused):
            if pc == base + 0x70000:
                u.emu_stop()
            elif pc in (base + 0x4e40, base + 0x4e48):
                ret()  # native lock boundary, no hardware needed
            elif pc == base + 0x4bdc:
                ret(base + ctx)
            elif pc == base + 0x60000:
                seen['smem_get'] += 1
                arg = u.reg_read(UC_ARM64_REG_X0)
                assert struct.unpack('<II', u.mem_read(arg, 8)) == (2, 480)
                assert struct.unpack('<I', u.mem_read(arg + 24, 4))[0] == 0x40000000
                u.mem_write(arg + 8, struct.pack('<I', 0 if case == 'zero-size' else 0x4000))
                u.mem_write(arg + 16, struct.pack('<Q', 0 if case in ('missing-fifo','lookup-error') else base + 0x48000))
                ret((1 << 63) | (7 if case == 'lookup-error' else 14) if case in ('missing-fifo','lookup-error') else 0)
            elif pc == base + 0x60004:
                seen['link_start'] += 1
                w(core + 28, 1)  # model callback: negotiation started, no reply
                ret()
            elif pc == base + 0x2eb8:
                seen['inner_results'].append(u.reg_read(UC_ARM64_REG_X0) & 0xffffffff)
        u.hook_add(UC_HOOK_CODE, hook)
        for attempt in range(2):
            u.reg_write(UC_ARM64_REG_SP, base + 0x7f000)
            u.reg_write(UC_ARM64_REG_LR, base + 0x70000)
            u.reg_write(UC_ARM64_REG_X0, base + 0x46000)
            u.reg_write(UC_ARM64_REG_X1, base + 0x49000)
            u.reg_write(UC_ARM64_REG_X2, base + 0x49008)
            u.emu_start(base + 0x183c, base + 0x70004, count=10000)
            assert u.reg_read(UC_ARM64_REG_PC) == base + 0x70000
            assert u.reg_read(UC_ARM64_REG_X0) == 0
            assert readw(0x49000) == 1 and readw(0x49008) == 0
        acquired = case in ('ready-empty', 'invalid-rx-write')
        assert seen['link_start'] == int(acquired)
        assert readw(ctx + 268) == (0x4000 if acquired else 0)
        assert readw(indices) == (8 if case == 'peer-read-nonzero' else 0)
        expected = 0 if case == 'ready-empty' else 0xfffffff5
        assert seen['inner_results'] == [expected, expected], (case, seen)
        if symbols:
            report = struct.unpack('<24Q', u.mem_read(base + symbols['gl_report'], 192))
            assert report[8] == 2
            if 'gl_observe_receive_lookup' in symbols:
                extra = struct.unpack('<8Q', u.mem_read(base + symbols['gl_report'] + 192, 64))
                assert report[22] == seen['smem_get']
                assert report[23] == (((1 << 63) | (7 if case == 'lookup-error' else 14)) if case in ('missing-fifo','lookup-error') else 0)
                assert extra[:6] == (0 if case == 'zero-size' else 0x4000, int(case not in ('missing-fifo','lookup-error')), 2, 480, 0x40000000, 0x40000000)
            assert report[9] == (0 if expected == 0 else (1 << 64) - 11)
            assert report[16:22] == (int(acquired), 0x4000 if acquired else 0,
                                    8 if case == 'peer-read-nonzero' else 0, 0, 0,
                                    3 if case == 'invalid-rx-write' else 0)
        results.append({'base': hex(base), 'case': case, 'public_status': 'Success',
                        'public_native_result': 0, 'public_link_state': 1, **seen})
print(json.dumps({'status': 'PASS', 'scope': 'Original ARM; modeled SMEM and core callback; no hardware qualification',
                  'cases': results}, indent=2))

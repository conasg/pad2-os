#!/usr/bin/env python3
"""Replay pinned native RX/parser/release bodies, including the shutdown hook.

Only transport methods, Stall and debug output are modeled. This is not a
claim about the remote firmware's ACK layout or actual transport behaviour.
"""
import argparse
import hashlib
import json
import struct
from pathlib import Path

from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import *

PINS = {
    'original': '5b398538d48b9db4465b7b4d8198a6e16a47d46040aef5a034eed249c84c4bd2',
    'notification-r3': '6b7db3208834fe5ab4dba1bce520fa84879775f45f83826f8deddc8aa07e60ed',
    'candidate-r19': '4781f39321cebca31fe84497e185628847867fca4d9f1b37cfe1900da13e75d3',
}
ERROR = lambda n: (1 << 63) | n


def replay(image, base, case, integrated=False, release_error=False, revised=False, diagnostics=0):
    u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    u.mem_map(base, 0x80000)
    u.mem_write(base, image)
    def q(rva, value):
        u.mem_write(base + rva, struct.pack('<Q', value))
    # Native absolute pointers must be relocated, just as by the PE loader.
    pe = struct.unpack_from('<I', image, 60)[0]
    rel, extent = struct.unpack_from('<II', image, pe + 24 + 112 + 5 * 8)
    at = rel
    while at < rel + extent:
        page, size = struct.unpack_from('<II', image, at)
        assert size >= 8 and size % 2 == 0 and at + size <= rel + extent
        for pos in range(at + 8, at + size, 2):
            entry = struct.unpack_from('<H', image, pos)[0]
            assert entry >> 12 in (0, 10)
            if entry >> 12 == 10:
                rva = page + (entry & 4095)
                q(rva, struct.unpack_from('<Q', image, rva)[0] + base)
        at += size
    transport, channel, bs = base + 0x40000, base + 0x41000, base + 0x42000
    tx, poll, wait, done, debug, finish, end = [base + 0x60000 + 4 * n for n in range(7)]
    q(0xb260, transport); q(0xb268, channel); q(0xb6e8, bs)
    q(0x40000 + 5 * 8, tx); q(0x40000 + 16 * 8, poll)
    q(0x40000 + 8 * 8, done); q(0x42000 + 31 * 8, wait)
    u.mem_write(base + 0xb270, bytes([1, 1, 0, 0]))
    packet = [0x800a, 1, 0x47]
    if case == 'status-zero': packet.append(0)
    if case == 'rejected': packet.append(1)
    if case == 'oversize': packet.extend([0, 0])
    if case == 'wrong-type': packet[1] = 2
    if case == 'wrong-owner': packet[0] = 0x800b
    if case == 'unrelated': packet = [0x800a, 1, 0, 0x12345678]
    data = struct.pack('<' + 'I' * len(packet), *packet)
    if case == 'short': data = data[:8]
    ptr = base + 0x50000
    u.mem_write(ptr, data)
    # Fill beyond the supplied packet so a parser over-read is observable even
    # though Unicorn memory is page-granular. The read hook rejects any access.
    u.mem_write(ptr + len(data), bytes([0xa5]) * 64)
    initial_sp = base + 0x7f000
    u.reg_write(UC_ARM64_REG_SP, initial_sp)
    u.reg_write(UC_ARM64_REG_LR, end)
    stats = {'send': 0, 'poll': 0, 'wait': 0, 'release': 0,
             'parser_enter': 0, 'parser_status': [], 'debug': 0}
    poll_lr = []
    def ret(value=0):
        u.reg_write(UC_ARM64_REG_X0, value)
        u.reg_write(UC_ARM64_REG_PC, u.reg_read(UC_ARM64_REG_LR))
    def enter_rx():
        for reg in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X5):
            u.reg_write(reg, 0)
        u.reg_write(UC_ARM64_REG_X3, ptr)
        u.reg_write(UC_ARM64_REG_X4, len(data))
        u.reg_write(UC_ARM64_REG_PC, base + 0x26b0)
    def read_hook(uc, access, address, size, value, _):
        if ptr <= address < ptr + 0x100:
            assert address + size <= ptr + len(data), (case, 'native packet over-read')
            assert stats['release'] == 0, (case, 'packet read after RX return')
    def hook(uc, pc, size, _):
        if pc == end:
            uc.emu_stop(); return
        if pc == base + 0x2d80: stats['parser_enter'] += 1
        if pc == base + 0x3514:
            result = struct.unpack('<Q', u.mem_read(u.reg_read(UC_ARM64_REG_X29) - 8, 8))[0]
            stats['parser_status'].append(hex(result))
        if pc == base + 0x5bd0:
            stats['debug'] += 1; ret(); return
        if pc == tx:
            stats['send'] += 1
            assert u.reg_read(UC_ARM64_REG_X0) == channel
            assert u.reg_read(UC_ARM64_REG_X1) == 0x47
            assert u.reg_read(UC_ARM64_REG_X3) == 12
            assert bytes(u.mem_read(u.reg_read(UC_ARM64_REG_X2), 12)) == struct.pack('<III', 0x800a, 1, 0x47)
            u.mem_write(u.reg_read(UC_ARM64_REG_X5), bytes(4)); ret(); return
        if pc == poll:
            stats['poll'] += 1
            u.mem_write(u.reg_read(UC_ARM64_REG_X1), bytes(4))
            u.mem_write(base + 0xb272, b'\1')
            if stats['poll'] > 1:
                ret(); return
            poll_lr.append(u.reg_read(UC_ARM64_REG_LR))
            u.reg_write(UC_ARM64_REG_LR, finish)
            enter_rx(); return
        if pc == finish:
            # Transport poll callback is void; its enclosing transport returns
            # success here. RX release failure is independently injected below.
            u.reg_write(UC_ARM64_REG_PC, poll_lr.pop())
            u.reg_write(UC_ARM64_REG_X0, 0); return
        if pc == done:
            stats['release'] += 1
            assert u.reg_read(UC_ARM64_REG_X0) == channel
            assert u.reg_read(UC_ARM64_REG_X1) == ptr
            assert u.reg_read(UC_ARM64_REG_X2) == 1
            assert stats['release'] == 1, 'RX buffer released twice'
            u.mem_write(u.reg_read(UC_ARM64_REG_X3), bytes(4))
            ret(ERROR(7) if release_error else 0); return
        if pc == wait:
            stats['wait'] += 1
            assert u.reg_read(UC_ARM64_REG_X0) == 10000
            ret(); return
    u.hook_add(UC_HOOK_CODE, hook)
    u.hook_add(UC_HOOK_MEM_READ, read_hook)
    if integrated:
        # Enter the actual public protocol method, not just its inner target.
        assert struct.unpack_from('<Q', image, 0xb0b8 + 19 * 8)[0] == 0x1ce0
        entry = base + 0x1ce0
    else:
        assert case != 'short', 'do not run known unsafe original parser on short packet'
        enter_rx(); entry = base + 0x26b0
    u.emu_start(entry, end + 4, count=300000)
    assert u.reg_read(UC_ARM64_REG_PC) == end, 'instruction limit exceeded'
    assert u.reg_read(UC_ARM64_REG_SP) == initial_sp, 'stack imbalance'
    assert stats['release'] == 1
    owns = revised and integrated and case in ('ack', 'status-zero', 'rejected', 'oversize', 'short')
    assert stats['parser_enter'] == (0 if case == 'short' or owns else 1)
    result = u.reg_read(UC_ARM64_REG_X0)
    if integrated:
        expected_delivery = (0 if case in ('ack', 'status-zero') else ERROR(7)
                             if case in ('rejected', 'oversize') else ERROR(18))
        if revised and (case == 'short' or (owns and release_error)):
            expected_delivery = ERROR(7)
        assert result == expected_delivery, (case, hex(result), hex(expected_delivery))
        assert stats['send'] == 1 and stats['poll'] <= 100
    if case != 'short' and not owns:
        expected = 0 if case in ('wrong-owner', 'unrelated') else ERROR(2)
        if release_error: expected |= ERROR(7)
        assert stats['parser_status'] == [hex(expected)], stats
    else:
        assert stats['parser_status'] == []
    assert bytes(u.mem_read(base + 0xb273, 1)) == (b'\0' if owns or case == 'short' else b'\1')
    if diagnostics:
        report = base + 0x52000
        q(0x51ff8, 0x1122334455667788); q(0x520a0, 0x8877665544332211)
        u.reg_write(UC_ARM64_REG_X0, report); u.reg_write(UC_ARM64_REG_LR, end)
        u.emu_start(base + diagnostics, end + 4, count=2000)
        assert u.reg_read(UC_ARM64_REG_PC) == end and u.reg_read(UC_ARM64_REG_X0) == 0
        d = struct.unpack('<20Q', u.mem_read(report, 160))
        assert d[0] == 0x5041443253443031
        assert d[1] == (6 if integrated else 0)
        assert d[6] == stats['poll'] and d[7] == int(integrated)
        if integrated:
            assert d[8] == len(data)
            assert d[9:12] == tuple(packet[:2] + ([0] if case == 'short' else packet[2:3]))
            assert d[12] == (2 if case == 'short' else 1 if owns else 3)
            assert d[13] == (ERROR(7) if owns and release_error else 0)
            assert d[16] == (ERROR(7) if case == 'short' or owns and release_error else 0)
            assert d[17] == result
        assert u.mem_read(report - 8, 8) == struct.pack('<Q', 0x1122334455667788)
        assert u.mem_read(report + 160, 8) == struct.pack('<Q', 0x8877665544332211)
    return {'base': hex(base), 'case': case, 'integrated': integrated,
            'release_error_injected': release_error, 'delivery_status': hex(result), **stats}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--original', type=Path, required=True)
    p.add_argument('--notification-r3', type=Path, required=True)
    p.add_argument('--candidate-r19', type=Path, required=True)
    p.add_argument('--revised-dir', type=Path)
    p.add_argument('--combined-dir', type=Path)
    a = p.parse_args()
    results, identities, metadata = [], {}, {}
    images = {name: getattr(a, name.replace('-', '_')).read_bytes() for name in PINS}
    if a.revised_dir:
        revised = (a.revised_dir / 'PmicGlinkDxe.shutdown-test.efi').read_bytes()
        manifest = json.loads((a.revised_dir / 'manifest.json').read_text())
        assert manifest['inputSHA256'] == PINS['original']
        assert hashlib.sha256(revised).hexdigest() == manifest['outputSHA256']
        # No replacement of the native parser or receive-release routine.
        for begin, end in ((0x2080, 0x2124), (0x26b4, 0x277c), (0x2d80, 0x3524)):
            assert revised[begin:end] == images['original'][begin:end]
        images['revised'] = revised
        metadata['revised'] = manifest['symbols']
    if a.combined_dir:
        combined = (a.combined_dir / 'PmicGlinkDxe.usb-power.efi').read_bytes()
        manifest = json.loads((a.combined_dir / 'manifest.json').read_text())
        assert manifest['inputSHA256'] in ('37bdfb27552f0b99f9ecc2f18a548b0c4cbd298feedeb743caa4d74b71c5683a','d9af21a026e17cb558d20ecad758021b5f1ef6bc189cc4c0dd0c87f48af2a5f1')
        assert hashlib.sha256(combined).hexdigest() == manifest['outputSHA256']
        for begin, end in ((0x2080, 0x2124), (0x26b4, 0x277c), (0x2d80, 0x3524)):
            assert combined[begin:end] == images['original'][begin:end]
        images['combined'] = combined
        metadata['combined'] = manifest['shutdownSymbols']
    for name, image in images.items():
        digest = hashlib.sha256(image).hexdigest()
        if name in PINS: assert digest == PINS[name], (name, digest)
        identities[name] = digest
        for base in (0x40000000, 0x80000000, 0x140000000):
            for release_error in (False, True):
                cases = ['ack', 'status-zero', 'rejected', 'oversize', 'wrong-type', 'wrong-owner', 'unrelated']
                if name != 'original': cases.append('short')
                for case in cases:
                    diag = metadata.get(name, {}).get('shutdown_diagnostics', 0)
                    row = replay(image, base, case, name != 'original', release_error, name in metadata, diag)
                    row['image'] = name
                    results.append(row)
            if name in metadata:
                # Outside an active shutdown delivery the hook must preserve
                # the native callback, including a shutdown-shaped packet.
                for release_error in (False, True):
                    for case in ['ack', 'status-zero', 'rejected', 'oversize', 'wrong-type', 'wrong-owner', 'unrelated']:
                        row = replay(image, base, case, False, release_error, True, metadata[name].get('shutdown_diagnostics', 0))
                        row['image'] = name
                        row['inactive_forwarding'] = True
                        results.append(row)
    print(json.dumps({'status': 'PASS', 'scope': 'actual pinned ARM parser and release; modeled transport/debug/Stall; not hardware',
                      'input_sha256': identities, 'cases': results,
                      'negative_control': 'r3 and r19 accept valid ACK despite injected RX-release failure when enclosing poll succeeds.',
                      'revised_checked': bool(a.revised_dir), 'combined_checked': bool(a.combined_dir)}, indent=2))


if __name__ == '__main__':
    main()

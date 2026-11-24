#!/usr/bin/env python3
"""Capture vendor request construction, stopping BEFORE transport submission.

Run with Linux Unicorn. No controller, storage media, secure world or device I/O
is modeled. Allocation of a transfer slot and memset are explicit host stubs.
The binary is hash pinned; only original ARM64 constructors build each request.
"""
import argparse
import hashlib
import json
import struct
from pathlib import Path

import pefile
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm64_const import (
    UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2,
    UC_ARM64_REG_X3, UC_ARM64_REG_X4, UC_ARM64_REG_X5,
    UC_ARM64_REG_X30, UC_ARM64_REG_SP, UC_ARM64_REG_PC,
    UC_ARM64_REG_CPACR_EL1,
)

EXPECTED = '964ee3a32a8825a78ae4567413bafe188bb6242eed82a3a63976217bcc1b2276'
REGS = [UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2,
        UC_ARM64_REG_X3, UC_ARM64_REG_X4, UC_ARM64_REG_X5]
HANDLE, HOST, QUERY, DATA, STOP = 0x100000, 0x101000, 0x102000, 0x110000, 0x180000


def capture(binary, name, entry, args, query=None, lun=0):
    pe = pefile.PE(data=binary)
    mapped = pe.get_memory_mapped_image()
    machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    machine.mem_map(0, (max(len(mapped), pe.OPTIONAL_HEADER.SizeOfImage)+4095) & ~4095)
    machine.mem_write(0, mapped)
    machine.mem_map(0x100000, 0x100000)
    machine.mem_map(0x400000, 0x100000)
    machine.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
    machine.reg_write(UC_ARM64_REG_SP, 0x4ff000)
    machine.reg_write(UC_ARM64_REG_X30, STOP)
    machine.mem_write(HANDLE, struct.pack('<Q', HOST))
    machine.mem_write(HANDLE+10, bytes([lun]))
    machine.mem_write(QUERY, struct.pack('<Q', HOST))
    if query:
        for offset, value in query.items():
            machine.mem_write(QUERY+offset, value)
    for reg, value in zip(REGS, args):
        machine.reg_write(reg, value)
    result = []
    stubs = []

    def hook(m, pc, size, data):
        if pc == 0x13acc:  # memset(dst, value, count)
            dst, value, count = [m.reg_read(r) for r in REGS[:3]]
            assert count <= 4096
            m.mem_write(dst, bytes([value & 255])*count)
            m.reg_write(UC_ARM64_REG_PC, m.reg_read(UC_ARM64_REG_X30))
            stubs.append('memset')
        elif pc == 0x11314:  # reserve transfer slot; no controller activity
            envelope = m.reg_read(UC_ARM64_REG_X1)
            async_flag = bytes(m.mem_read(envelope+5, 1))
            m.mem_write(envelope, bytes(200))
            m.mem_write(envelope+5, async_flag)
            m.reg_write(UC_ARM64_REG_X0, 0)
            m.reg_write(UC_ARM64_REG_PC, m.reg_read(UC_ARM64_REG_X30))
            stubs.append('reserve_transfer_slot_success')
        elif pc == 0x105bc:
            envelope = bytes(m.mem_read(m.reg_read(UC_ARM64_REG_X1), 200))
            result.append(envelope)
            m.emu_stop()
        elif pc in (0x10d0, 0xe73c, STOP):
            raise AssertionError(f'{name}: unexpected error/return at {pc:#x}')

    machine.hook_add(UC_HOOK_CODE, hook)
    machine.emu_start(entry, STOP, count=10000)
    assert len(result) == 1, f'{name}: did not reach bounded submit boundary'
    envelope = result[0]
    return dict(name=name, entry=hex(entry), lun=lun,
                requestHex=envelope.hex(), stubCalls=stubs,
                transaction=envelope[72], operation=envelope[92],
                queryIdn=envelope[93], flags=envelope[73])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--binary', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    binary = args.binary.read_bytes()
    assert hashlib.sha256(binary).hexdigest() == EXPECTED
    cases = []
    for name, entry, values, lun in [
        ('read10', 0xb314, [HANDLE, DATA, 8, 2, 0, 0], 0),
        ('write10', 0xb4f4, [HANDLE, DATA, 8, 2, 0, 0], 0),
        ('unmap', 0xb6e4, [HANDLE, 8, 2], 0),
        ('sync_cache', 0xb858, [HANDLE, 8, 2], 0),
        ('test_unit_ready', 0xb97c, [HANDLE], 0),
        ('wake_device', 0xbaa8, [HANDLE, 1], 0xd0),
        ('sleep_device', 0xbaa8, [HANDLE, 2], 0xd0),
        ('request_sense', 0xbbb4, [HANDLE, 0xd0], 0xd0),
        ('inquiry', 0xbcc8, [HANDLE], 0),
        ('rpmb_security_out', 0xd768, [HANDLE, DATA], 0xc4),
    ]:
        cases.append(capture(binary, name, entry, values, lun=lun))
    for name, entry, ident, value, operation in [
        ('read_device_descriptor', 0xe958, 0, 0, None),
        ('read_boot_lun_attribute', 0xed48, 0, 0, None),
        ('set_boot_lun_attribute', 0xeef4, 0, 2, None),
        ('read_device_init_flag', 0xeb34, 1, 0, 0),
        ('set_device_init_flag', 0xeb34, 1, 0, 1),
        ('set_poweron_writeprotect', 0xeb34, 3, 0, 1),
        ('set_purge', 0xeb34, 6, 0, 1),
        ('set_writebooster', 0xeb34, 14, 1, 1),
        ('clear_device_init_flag', 0xeb34, 1, 0, 2),
        ('nop', 0xf09c, 0, 0, None),
    ]:
        q = {9: bytes([ident]), 12: struct.pack('<I', value),
             32: struct.pack('<I', 64), 40: struct.pack('<Q', DATA)}
        values = [QUERY] if operation is None else [QUERY, operation]
        cases.append(capture(binary, name, entry, values, query=q))
    args.output.write_text(json.dumps(dict(
        binarySHA256=EXPECTED,
        scope='Original ARM64 request construction to pre-submit boundary only. '
              'Transfer-slot reservation and memset stubbed. No media/controller/secure world.',
        cases=cases), indent=2)+'\n')
    print(f'PASS: {len(cases)} original request constructors captured without transport execution')


if __name__ == '__main__':
    main()

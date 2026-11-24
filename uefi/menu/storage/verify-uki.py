#!/usr/bin/env python3
"""Independently check the narrow Pad2 single-profile ARM64 UKI format.

This is a structural/content check, not signature or hardware qualification.
It deliberately does not implement a general-purpose PE loader.
"""
import hashlib
import struct


def verify(image, expected):
    def require(ok, why):
        if not ok:
            raise ValueError(why)

    require(len(image) >= 64 and image[:2] == b'MZ', 'DOS header')
    pe = struct.unpack_from('<I', image, 60)[0]
    require(64 <= pe <= len(image) - 24, 'PE offset')
    require(image[pe:pe + 4] == b'PE\0\0', 'PE signature')
    machine, count = struct.unpack_from('<HH', image, pe + 4)
    opt_size = struct.unpack_from('<H', image, pe + 20)[0]
    opt = pe + 24
    require(machine == 0xaa64, 'ARM64 machine')
    require(1 <= count <= 96 and opt_size >= 112, 'header bounds')
    table = opt + opt_size
    require(table + count * 40 <= len(image), 'section table extent')
    require(struct.unpack_from('<H', image, opt)[0] == 0x20b, 'PE32+ magic')
    require(struct.unpack_from('<H', image, opt + 68)[0] == 10, 'EFI application subsystem')
    entry, = struct.unpack_from('<I', image, opt + 16)
    image_size, header_size = struct.unpack_from('<II', image, opt + 56)
    require(table + count * 40 <= header_size <= len(image), 'header size')
    raw_ranges, virtual_ranges, sections = [], [], {}
    entry_executable = False
    for i in range(count):
        off = table + 40 * i
        name = image[off:off + 8].rstrip(b'\0').decode('ascii')
        vs, va, size, raw = struct.unpack_from('<IIII', image, off + 8)
        flags, = struct.unpack_from('<I', image, off + 36)
        require(name and name not in sections, 'duplicate/empty section')
        require(vs <= size or name not in expected, 'payload virtual/raw extent')
        require(va + max(vs, size) <= image_size, 'virtual image extent')
        if size:
            require(header_size <= raw and raw + size <= len(image), 'raw section extent')
            require(all(raw + size <= a or raw >= z for a, z in raw_ranges), 'raw section overlap')
            raw_ranges.append((raw, raw + size))
        if max(vs, size):
            end = va + max(vs, size)
            require(va >= header_size, 'section overlaps virtual headers')
            require(all(end <= a or va >= z for a, z in virtual_ranges), 'virtual section overlap')
            virtual_ranges.append((va, end))
        if va <= entry < va + vs and flags & 0x20000000:
            entry_executable = True
        data = image[raw:raw + vs] if size else b''
        sections[name] = {'bytes': vs, 'sha256': hashlib.sha256(data).hexdigest()}
        if name in expected:
            require(data == expected[name], 'payload mismatch: ' + name)
    require(entry_executable, 'executable entry point')
    require('.profile' not in sections, 'multiple profiles not qualified')
    require(all(name in sections for name in expected), 'missing required section')
    require('.reloc' in sections, 'relocation section required')
    return {'status': 'PASS', 'machine': 'ARM64', 'subsystem': 'EFI application',
            'sections': sections, 'scope': 'Structure and exact embedded contents only; no signature or boot claim'}

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""End-to-end test for caihong-uki.py: verification, atomic install, retention, removal."""
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def make_synthetic_uki(release: str, payload_tag: bytes) -> bytes:
    """Build a minimal valid ARM64 PE32+ UKI accepted by verify-uki.py."""
    sections_spec = [
        (b'.text', b'\xc0\x03\x5f\xd6' + b'\x00' * 12, 0x60000020),
        (b'.reloc', b'\x00' * 16, 0x42000040),
        (b'.linux', b'MZ' + b'\x00' * 54 + b'ARM\x64' + payload_tag, 0x40000040),
        (b'.initrd', b'\x1f\x8b\x08\x00' + payload_tag, 0x40000040),
        (b'.dtb', b'\xd0\x0d\xfe\xed' + struct.pack('>I', 64) + b'\x00' * 56, 0x40000040),
        (b'.cmdline', b'root=PARTLABEL=debian ro', 0x40000040),
        (b'.osrel', b'ID=debian\nNAME="Debian"\n', 0x40000040),
        (b'.uname', release.encode('utf-8'), 0x40000040),
    ]
    pe_off = 0x80
    opt_size = 240
    headers_size = 0x1000
    sec_rva = 0x1000
    sec_raw = 0x1000

    sec_headers = bytearray()
    sec_bodies = bytearray()
    reloc_rva = reloc_size = 0
    for name, body, chars in sections_spec:
        vsize = len(body)
        rsize = (vsize + 0xfff) & ~0xfff
        if name == b'.reloc':
            reloc_rva, reloc_size = sec_rva, vsize
        sec_headers += struct.pack(
            '<8sIIIIIIHHI',
            name.ljust(8, b'\0'), vsize, sec_rva, rsize, sec_raw, 0, 0, 0, 0, chars,
        )
        sec_bodies += body + b'\x00' * (rsize - vsize)
        sec_rva += rsize
        sec_raw += rsize

    dos = bytearray(pe_off)
    dos[0:2] = b'MZ'
    struct.pack_into('<I', dos, 0x3c, pe_off)
    coff = struct.pack('<4sHHIIIHH', b'PE\0\0', 0xaa64, len(sections_spec), 0, 0, 0, opt_size, 0x2022)
    opt = bytearray(opt_size)
    struct.pack_into('<H', opt, 0, 0x20b)          # PE32+
    struct.pack_into('<I', opt, 16, 0x1000)        # AddressOfEntryPoint (.text)
    struct.pack_into('<I', opt, 32, 0x1000)        # SectionAlignment
    struct.pack_into('<I', opt, 36, 0x1000)        # FileAlignment
    struct.pack_into('<I', opt, 56, sec_rva)       # SizeOfImage
    struct.pack_into('<I', opt, 60, headers_size)  # SizeOfHeaders
    struct.pack_into('<H', opt, 68, 10)            # Subsystem = EFI_APPLICATION
    struct.pack_into('<I', opt, 108, 16)           # NumberOfRvaAndSizes
    struct.pack_into('<II', opt, 112 + 5 * 8, reloc_rva, reloc_size)  # BaseReloc dir

    header_blob = bytes(dos) + coff + bytes(opt) + bytes(sec_headers)
    assert len(header_blob) <= headers_size
    return header_blob + b'\x00' * (headers_size - len(header_blob)) + bytes(sec_bodies)


def main():
    repo = Path(__file__).resolve().parent.parent.parent
    boot = repo / 'uefi/boot'
    storage = repo / 'uefi/src/storage'
    helper = repo / 'cli/caihong-boot/caihong-uki.py'

    sp = importlib.util.spec_from_file_location('entries', boot / 'managed-entries.py')
    me = importlib.util.module_from_spec(sp)
    sp.loader.exec_module(me)

    with tempfile.TemporaryDirectory(prefix='pad2-uki-test-') as td:
        tmp = Path(td)
        tool = tmp / 'boot-store-tool'
        subprocess.run(['clang', '-Wall', '-Wextra', '-Werror',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        str(storage / 'boot-store-tool.c'), '-o', str(tool)], check=True)

        # Fake ESP with Android (default) + built-in Linux + one third-party EFI entry.
        esp = tmp / 'esp'
        (esp / 'EFI/PAD2').mkdir(parents=True)
        (esp / 'EFI/Linux').mkdir(parents=True)
        (esp / 'EFI/Linux/thirdparty.efi').write_bytes(b'preserve-me')
        guid = '13583fae-a3f9-57f3-a971-76d7154ed8f5'
        initial = {'timeout': 5, 'entries': [
            {'number': 0, 'label': 'Android', 'kind': 'android'},
            {'number': 1, 'label': 'Linux', 'kind': 'linux'},
            {'number': 9, 'label': 'Other OS', 'kind': 'efi', 'partition': 16,
             'start': 100000, 'size': 1000000, 'guid': guid, 'path': '\\EFI\\Linux\\thirdparty.efi'},
        ]}
        (esp / 'EFI/PAD2/BOOT0.BIN').write_bytes(me.encode(initial, 1))
        (esp / 'EFI/PAD2/BOOT1.BIN').write_bytes(bytes(65536))

        mods = tmp / 'modules'
        for rel in ('7.3.0-caihong-v1', '7.3.0-caihong-v2', '7.3.0-caihong-v3'):
            (mods / rel).mkdir(parents=True)
            (mods / rel / 'modules.dep').write_text('')

        def run_helper(*args, ok=True):
            r = subprocess.run([sys.executable, str(helper), *map(str, args)],
                               text=True, capture_output=True)
            assert (r.returncode == 0) == ok, (args, r.stdout, r.stderr)
            return json.loads(r.stdout) if ok else r.stderr

        # 1. Verify rejects missing modules and accepts matching modules.
        uki1 = tmp / 'v1.efi'
        uki1.write_bytes(make_synthetic_uki('7.3.0-caihong-v1', b'kernel-v1'))
        run_helper('verify', '--image', uki1, '--modules-root', tmp / 'empty', ok=False)
        v1 = run_helper('verify', '--image', uki1, '--modules-root', mods)
        assert v1['release'] == '7.3.0-caihong-v1'

        # 2. Install v1, repeat install (idempotent), then v2, then v3 with keep=2.
        common = ['--esp-mount', esp, '--tool', tool, '--part-number', '16',
                  '--part-start', '100000', '--part-size', '1000000', '--part-guid', guid, '--keep', '2']
        r1 = run_helper('install', '--image', uki1, *common)
        assert r1['status'] == 'INSTALLED' and r1['registry']['order'][0] == 0  # Android stays default!
        assert r1['registry']['timeout'] == 5
        labels1 = {e['number']: e['label'] for e in r1['registry']['entries']}
        assert labels1[r1['entry_number']] == 'Debian', labels1

        r1_dup = run_helper('install', '--image', uki1, *common)
        assert r1_dup['already_present'] is True

        uki2 = tmp / 'v2.efi'
        uki2.write_bytes(make_synthetic_uki('7.3.0-caihong-v2', b'kernel-v2'))
        r2 = run_helper('install', '--image', uki2, *common)
        assert r2['pruned_entries'] == [] and r2['unlinked_files'] == []
        labels2 = {e['number']: e['label'] for e in r2['registry']['entries']}
        assert labels2[r2['entry_number']] == 'Debian', labels2
        assert labels2[r1['entry_number']] == 'Debian (previous)', labels2

        # 3. Install v3 while pretending v1 is currently RUNNING -> must protect v1 AND prune v2 instead!
        uki3 = tmp / 'v3.efi'
        uki3.write_bytes(make_synthetic_uki('7.3.0-caihong-v3', b'kernel-v3'))
        r3 = run_helper('install', '--image', uki3, '--running-release', '7.3.0-caihong-v1', *common)
        assert r3['pruned_entries'] == [r2['entry_number']], r3
        assert r3['unlinked_files'] == [r2['filename']], r3
        assert (esp / 'EFI/Linux' / r1['filename']).is_file()
        assert (esp / 'EFI/Linux' / r3['filename']).is_file()
        assert not (esp / 'EFI/Linux' / r2['filename']).exists()
        assert (esp / 'EFI/Linux/thirdparty.efi').is_file()
        assert r3['registry']['order'][0] == 0  # Android still default!
        labels3 = {e['number']: e['label'] for e in r3['registry']['entries']}
        assert labels3[r3['entry_number']] == 'Debian', labels3
        assert labels3[r1['entry_number']] == 'Debian (previous)', labels3
        assert labels3[9] == 'Other OS', labels3  # third-party label untouched!

        # 3b. sync-labels --drop-legacy-linux removes legacy kind='linux' cleanly while keeping Android & third-party.
        sl = run_helper('sync-labels', '--esp-mount', esp, '--tool', tool, '--drop-legacy-linux')
        assert sl['status'] == 'UPDATED', sl
        kinds = {e['kind'] for e in sl['registry']['entries']}
        assert 'linux' not in kinds and 'android' in kinds, sl
        assert any(e['number'] == 9 and e['label'] == 'Other OS' for e in sl['registry']['entries']), sl

        # 4. uki-remove refuses running kernel without --force, removes v3 cleanly, promotes v1 back to 'Debian'.
        run_helper('remove', '--number', r1['entry_number'], '--esp-mount', esp,
                   '--tool', tool, '--running-release', '7.3.0-caihong-v1', ok=False)
        rem = run_helper('remove', '--number', r3['entry_number'], '--esp-mount', esp,
                         '--tool', tool, '--running-release', '7.3.0-caihong-v1')
        assert rem['unlinked_files'] == [r3['filename']]
        assert not (esp / 'EFI/Linux' / r3['filename']).exists()
        assert (esp / 'EFI/Linux/thirdparty.efi').is_file()
        labels4 = {e['number']: e['label'] for e in rem['registry']['entries']}
        assert labels4[r1['entry_number']] == 'Debian', labels4

        print('PASS: caihong-uki end-to-end verification, atomic install, running-kernel protection, retention & removal')


if __name__ == '__main__':
    main()

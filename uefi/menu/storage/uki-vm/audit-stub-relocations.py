#!/usr/bin/env python3
"""Audit a source-built AArch64 ELF stub's relative relocations in its PE.

Requires pyelftools and pefile. This checks the GOT warning's concrete contents
and relocation conversion without changing linker policy to hide the warning.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from elftools.elf.elffile import ELFFile
import pefile


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--elf', type=Path, required=True)
    p.add_argument('--pe', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    pe_bytes = a.pe.read_bytes()
    pe = pefile.PE(data=pe_bytes)
    base = pe.OPTIONAL_HEADER.ImageBase
    with a.elf.open('rb') as f:
        elf = ELFFile(f)
        assert elf['e_machine'] == 'EM_AARCH64' and elf['e_type'] == 'ET_DYN'
        symbols = elf.get_section_by_name('.dynsym')
        assert not [s.name for s in symbols.iter_symbols() if s.name and s['st_shndx'] == 'SHN_UNDEF']
        dynamic = elf.get_section_by_name('.dynamic')
        assert not [t for t in dynamic.iter_tags() if t.entry.d_tag == 'DT_NEEDED']
        reloc = elf.get_section_by_name('.rela.dyn')
        expected = {}
        for r in reloc.iter_relocations():
            assert r['r_info_type'] == 1027 and r['r_info_sym'] == 0  # R_AARCH64_RELATIVE
            off, addend = r['r_offset'], r['r_addend']
            assert off not in expected
            expected[off] = addend
            assert struct.unpack('<Q', pe.get_data(off, 8))[0] == base + addend
        pe_relocs = []
        for block in pe.DIRECTORY_ENTRY_BASERELOC:
            for r in block.entries:
                if r.type == 0:
                    continue
                assert r.type == 10  # EFI_IMAGE_REL_BASED_DIR64
                pe_relocs.append(r.rva)
        assert len(set(pe_relocs)) == len(pe_relocs) and set(pe_relocs) == set(expected)
        got = []
        for name in ('.got', '.got.plt'):
            s = elf.get_section_by_name(name)
            assert s and s['sh_size'] % 8 == 0
            words = []
            for i in range(0, s['sh_size'], 8):
                address = s['sh_addr'] + i
                value = struct.unpack_from('<Q', s.data(), i)[0]
                if address in expected:
                    kind = 'relative pointer converted to PE DIR64'
                else:
                    assert value == 0 or (name == '.got' and i == 0 and value == dynamic['sh_addr'])
                    assert struct.unpack('<Q', pe.get_data(address, 8))[0] == value
                    kind = 'zero reserved word' if value == 0 else 'reserved ELF dynamic-table RVA, unchanged'
                words.append({'rva': address, 'elf_value': value, 'classification': kind})
            got.append({'section': name, 'bytes': s['sh_size'], 'words': words})
    bases = (0x40000000, 0x140000000, 0x8000000000)
    for target in bases:
        relocated = pefile.PE(data=pe_bytes)
        relocated.relocate_image(target)
        for off, addend in expected.items():
            assert struct.unpack('<Q', relocated.get_data(off, 8))[0] == target + addend
    report = {'status': 'PASS', 'elf_sha256': hashlib.sha256(a.elf.read_bytes()).hexdigest(),
              'pe_sha256': hashlib.sha256(pe_bytes).hexdigest(), 'relative_relocations': len(expected),
              'relocation_bases': list(bases), 'got': got, 'scope': __doc__,
              'limits': 'Relocation/content audit and absence of dynamic dependencies; not proof that every instruction path or target hardware behavior is correct'}
    a.output.write_text(json.dumps(report, indent=2) + '\n')
    print('PASS: ' + str(len(expected)) + ' ELF relative relocations preserved as PE DIR64 and checked at three bases')


if __name__ == '__main__':
    main()

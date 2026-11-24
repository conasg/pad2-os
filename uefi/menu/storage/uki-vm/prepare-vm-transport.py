#!/usr/bin/env python3
"""VM-only virtio_mmio debug-metadata adaptation; never modifies the source.

Retain every non-BTF section's bytes except ELF indexing/string tables, whose
complete symbol semantics must remain identical. Kernel modversion checks stay
enabled. This is not permission to strip/replace modules on the tablet.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
from elftools.elf.elffile import ELFFile


def read(path):
    with path.open('rb') as f:
        elf = ELFFile(f)
        if elf['e_machine'] != 'EM_AARCH64' or elf['e_type'] != 'ET_REL':
            raise ValueError('Expected ARM64 relocatable module')
        sections = {s.name: s.data() for s in elf.iter_sections()}
        symbols = []
        for s in elf.get_section_by_name('.symtab').iter_symbols():
            ix = s['st_shndx']
            section = elf.get_section(ix).name if isinstance(ix, int) else ix
            symbols.append((s.name, s['st_value'], s['st_size'], s['st_info']['bind'],
                            s['st_info']['type'], s['st_other']['visibility'], section))
        return sections, symbols


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--source', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    before, symbols = read(a.source)
    if b'name=virtio_mmio\0' not in before['.modinfo'] or '.BTF' not in before or '__versions' not in before:
        raise ValueError('Unexpected module profile')
    a.output.mkdir(parents=True, exist_ok=False)
    target = a.output / 'virtio_mmio.ko'
    subprocess.run(['aarch64-linux-gnu-objcopy', '--remove-section=.BTF', str(a.source), str(target)], check=True)
    after, new_symbols = read(target)
    if set(before) - set(after) != {'.BTF'} or set(after) - set(before) or symbols != new_symbols:
        raise ValueError('Unexpected section/symbol semantic change')
    changed = [n for n in before.keys() & after.keys() if before[n] != after[n]]
    if set(changed) - {'.symtab', '.strtab', '.shstrtab'}:
        raise ValueError('Non-metadata bytes changed')
    report = {'status': 'METADATA ADAPTATION VERIFIED; VM LOAD STILL REQUIRED',
              'source_sha256': hashlib.sha256(a.source.read_bytes()).hexdigest(),
              'adapted_sha256': hashlib.sha256(target.read_bytes()).hexdigest(),
              'removed_sections': ['.BTF'], 'indexing_tables_changed': sorted(changed),
              'all_other_retained_sections_identical': True, 'symbol_semantics_unchanged': len(symbols),
              'kernel_version_and_symbol_crc_checks_disabled': False,
              'scope': __doc__}
    (a.output / 'verification.json').write_text(json.dumps(report, indent=2) + '\n')
    print('PASS: removed only BTF metadata; retained code/ABI bytes and ' + str(len(symbols)) + ' symbol meanings')


if __name__ == '__main__':
    main()

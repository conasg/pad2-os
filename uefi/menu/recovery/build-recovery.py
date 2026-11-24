#!/usr/bin/env python3
"""Offline recovery derivative: only initrd contents/length change in pinned v10.
No device access. Never creates or edits disk partitions.
"""
import argparse
import gzip
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import subprocess
import sys


def module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline', type=Path, required=True)
    parser.add_argument('--output-dir', type=Path, required=True)
    parser.add_argument('--tools-dir', type=Path)
    args = parser.parse_args()
    out = args.output_dir.resolve()
    if out.exists():
        parser.error('output already exists')
    here = Path(__file__).resolve().parent
    menu = here.parent
    reference = module('reference', menu/'tools/prepare-raw-comparison.py')
    cpio = module('cpio', menu.parents[1]/'repro/cpio.py')
    original = args.baseline.read_bytes()
    raw, dtb = reference.extract(original)  # enforces qualified baseline hash
    header = struct.unpack_from('<8s13Q', raw, 0x800000)
    offset, size = header[6:8]
    start = 0x800000 + offset
    entries = cpio.unpack(gzip.decompress(raw[start:start+size]))
    replacement = (here/'init').read_bytes()
    if args.tools_dir:
        replacement = replacement.replace(b'log "PAD2 READ-ONLY RECOVERY READY"',
            b'/maintenance/e2fsck -V > /run/pad2-maintenance-version 2>&1 || fail "Maintenance tool startup"\nlog "PAD2 READ-ONLY MAINTENANCE READY"')
    assert replacement.startswith(b'#!/bin/sh\n')
    assert b'switch_root' not in replacement and b'mount -t ext4' not in replacement
    assert b'blockdev --setro' in replacement
    found = 0
    changed_entries = []
    for name, fields, body in entries:
        if name in ('init', './init'):
            body = replacement
            fields = list(fields)
            fields[6] = len(body)
            found += 1
        changed_entries.append((name, fields, body))
    assert found == 1
    if args.tools_dir:
        bundle=args.tools_dir.resolve()
        pins=json.loads((bundle/'manifest.json').read_text())
        files={str(p.relative_to(bundle)):p for p in (bundle/'maintenance').rglob('*') if p.is_file()}
        assert files.keys()==pins.keys()
        existing={name.lstrip('./') for name,_,_ in entries}
        for p in sorted([bundle/'maintenance']+list((bundle/'maintenance').rglob('*'))):
            assert not p.is_symlink()
            name=str(p.relative_to(bundle));assert name not in existing
            body=b'' if p.is_dir() else p.read_bytes()
            if p.is_file():assert hashlib.sha256(body).hexdigest()==pins[name]
            mode=0o40755 if p.is_dir() else (0o100755 if p.stat().st_mode&0o111 else 0o100644)
            fields=[len(changed_entries)+10000,mode,0,0,2 if p.is_dir() else 1,0,len(body),0,0,0,0,len(name)+1,0]
            changed_entries.append((name,fields,body))
    archive = cpio.pack(changed_entries)
    decoded = cpio.unpack(archive)
    assert decoded == changed_entries
    compressed = gzip.compress(archive, compresslevel=6, mtime=0)
    compressed = compressed[:9] + b'\xff' + compressed[10:]
    command_offset,command_size=header[8:10]
    command=raw[0x800000+command_offset:0x800000+command_offset+command_size]
    new_command_offset=command_offset
    if len(compressed)>command_offset-offset:
        new_command_offset=(offset+len(compressed)+4095)&~4095
    assert new_command_offset+command_size<=header[10], 'recovery tools exceed existing payload gap'
    changed = bytearray(raw)
    extent=max(size,len(compressed))
    changed[start:start+extent] = compressed + bytes(extent-len(compressed))
    if new_command_offset!=command_offset:
        # Clear old command area only where it is not occupied by the new initrd.
        for i in range(command_offset,command_offset+command_size):
            if i>=offset+len(compressed):changed[0x800000+i]=0
        changed[0x800000+new_command_offset:0x800000+new_command_offset+command_size]=command
    struct.pack_into('<Q', changed, 0x800000+56, len(compressed))
    struct.pack_into('<Q', changed, 0x800000+64, new_command_offset)
    audit = bytearray(changed)
    for begin,end in [(start,start+extent),(0x800000+command_offset,0x800000+command_offset+command_size),(0x800000+new_command_offset,0x800000+new_command_offset+command_size),(0x800000+56,0x800000+72)]:
        audit[begin:end]=raw[begin:end]
    assert audit == raw and len(changed)==len(raw)
    assert changed[0x800000+new_command_offset:0x800000+new_command_offset+command_size]==command
    kernel = gzip.compress(changed, compresslevel=6, mtime=0)
    kernel = kernel[:9]+b'\xff'+kernel[10:]+dtb
    wrapper_header = bytearray(original[:4096])
    struct.pack_into('<I', wrapper_header, 8, len(kernel))
    wrapper = bytes(wrapper_header)+kernel+bytes(reference.ALIGN(len(kernel))-len(kernel))+bytes(4096)
    out.mkdir(parents=True)
    (out/'init').write_bytes(replacement)
    (out/'initramfs-recovery.cpio.gz').write_bytes(compressed)
    (out/'unpackaged.img').write_bytes(wrapper)
    image = out/('pad2-v19-maintenance-gzip-avb.img' if args.tools_dir else 'pad2-v18-recovery-gzip-avb.img')
    r = subprocess.run([sys.executable, str(menu/'package-install.py'),
        '--input', str(out/'unpackaged.img'), '--reference', str(args.baseline.resolve()),
        '--output', str(image)], capture_output=True, text=True, check=True)
    (out/'packaging.log').write_text(r.stdout)
    sha = lambda b: hashlib.sha256(b).hexdigest()
    report = {'status': 'RAM recovery candidate; hardware-unqualified; never flash',
              'imageSHA256': sha(image.read_bytes()), 'baselineSHA256': sha(original),
              'changed': ['init file inside initramfs', 'optional pinned maintenance tools', 'initrd size/optional command-offset field', 'gzip/AVB packaging'],
              'unchanged': ['UEFI firmware', 'Linux kernel', 'both DTBs', 'Android payload',
                            'command line bytes', 'all existing non-init archive entries', 'OS payload locations/container span'],
              'toolsBundled': bool(args.tools_dir), 'commandOffset': new_command_offset, 'commandMoved':new_command_offset!=command_offset, 'initSHA256': sha(replacement), 'initramfsBytes': len(compressed),
              'scope': 'RAM root; identity/size checks; internal sd devices set read-only; USB shell; no filesystem mount/backup/repair automatically',
              'limits': 'Needs fresh-session hardware boot and independent mount/readonly verification before backup. Console and USB root shell remain privileged. Tools, if bundled, are not run on storage automatically; internal storage remains read-only until an explicit later operation.'}
    (out/'manifest.json').write_text(json.dumps(report, indent=2)+'\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()

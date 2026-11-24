#!/usr/bin/env python3
"""Build persistent journal VM from the retained Python/virtio test root.

Runs in the disposable Linux tools container. Opens no block devices.
"""
import argparse
import gzip
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--base-root', type=Path, required=True)
    p.add_argument('--repo', type=Path, default=Path('/work/caihong-boot'))
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--paired-esp', action='store_true')
    p.add_argument('--active-index', action='store_true')
    a = p.parse_args()
    if a.paired_esp and a.active_index: p.error('Choose one guest mode')
    a.output.mkdir(parents=True, exist_ok=False)
    root = a.output / 'root'
    shutil.copytree(a.base_root, root, symlinks=True)
    if not a.paired_esp:
        shutil.rmtree(root / 'app'); (root / 'app').mkdir()
    else:
        # Keep the observing fixture and actual C writer, not the large UKI.
        (root / 'app/REAL-LINUX.EFI').unlink()
    (root / 'journal-root').mkdir()
    source = a.repo / 'uefi/menu/storage'
    shutil.copyfile(source / 'update-journal.py', root / 'app/update-journal.py')
    shutil.copyfile(source / 'uki-vm/guest-journal-crash.py', root / 'app/guest-journal-crash.py')
    if a.paired_esp:
        for name in ('publish-uki-offline.py', 'publish-uki-files.py', 'publish-intent.py', 'managed-entries.py', 'verify-uki.py'):
            shutil.copyfile(source / name, root / 'app' / name)
        shutil.copyfile(source / 'uki-vm/guest-journal-esp-crash.py', root / 'app/guest-journal-esp-crash.py')
    if a.active_index:
        for name in ('update-index.py', 'publish-channel.py', 'publish-intent.py', 'test-update-index.py'):
            shutil.copyfile(source / name, root / 'app' / name)
        shutil.copyfile(source / 'uki-vm/guest-index-crash.py', root / 'app/guest-index-crash.py')
    module = root / 'virtio_mmio.ko'
    assert hashlib.sha256(module.read_bytes()).hexdigest() == 'bf2d43cf3e3c0978a578e81d701dfa9e0140d2dc000eaa9dd3aae9477e6aff9b'
    queue = [(Path('/usr/sbin/mkfs.ext4'), root / 'usr/sbin/mkfs.ext4'),
             (Path('/usr/sbin/e2fsck'), root / 'usr/sbin/e2fsck')]
    copied = set()
    while queue:
        src, dest = queue.pop()
        if str(dest) in copied: continue
        copied.add(str(dest)); dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, dest); dest.chmod(src.stat().st_mode & 0o777)
        result = subprocess.run(['ldd', str(src)], capture_output=True, text=True)
        for line in result.stdout.splitlines():
            match = re.search(r'(?:=>\s*)?(/[^\s]+)', line)
            if match:
                dep = Path(match[1]); queue.append((dep, root / str(dep).lstrip('/')))
    init = '''#!/bin/sh
export PATH=/bin:/usr/bin:/usr/sbin
fail() { echo "PAD2 JOURNAL VM FAIL: $*"; poweroff -f; while :; do sleep 1; done; }
mount -t proc proc /proc || fail proc
mount -t sysfs sysfs /sys || fail sysfs
mount -t devtmpfs devtmpfs /dev || fail devtmpfs
insmod /virtio_mmio.ko || fail transport
i=0
while [ ! -b /dev/vda ] && [ "$i" -lt 50 ]; do sleep 0.1; i=$((i+1)); done
/usr/bin/python3.13 /app/guest-journal-crash.py || fail journal
poweroff -f
while :; do sleep 1; done
'''
    if a.paired_esp:
        init = init.replace('guest-journal-crash.py', 'guest-journal-esp-crash.py')
    if a.active_index:
        init = init.replace('guest-journal-crash.py', 'guest-index-crash.py')
    (root / 'init').write_text(init); (root / 'init').chmod(0o755)
    spec = importlib.util.spec_from_file_location('cpio', a.repo / 'repro/cpio.py')
    cpio = importlib.util.module_from_spec(spec); spec.loader.exec_module(cpio)
    entries = []
    for ino, file in enumerate(sorted(root.rglob('*')), 1):
        s = file.lstat()
        data = os.readlink(file).encode() if file.is_symlink() else file.read_bytes() if file.is_file() else b''
        entries.append((file.relative_to(root).as_posix(), [ino, s.st_mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, 0, 0], data))
    # The base builder leaves console creation to cpio packing, not its tree.
    entries.append(('dev/console', [len(entries)+1, stat.S_IFCHR | 0o600, 0, 0, 1, 0, 0, 0, 0, 5, 1, 0, 0], b''))
    payload = gzip.compress(cpio.pack(entries), compresslevel=6, mtime=0)
    (a.output / 'guest.cpio.gz').write_bytes(payload)
    report = {'status': 'BUILT; NOT BOOTED', 'initramfs_sha256': hashlib.sha256(payload).hexdigest(),
              'module_sha256': hashlib.sha256(module.read_bytes()).hexdigest(),
              'paired_esp': a.paired_esp,
              'active_index': a.active_index,
              'source_sha256': {f.name: hashlib.sha256(f.read_bytes()).hexdigest() for f in sorted((root / 'app').glob('*.py'))},
              'copied_dependencies_sha256': {str(Path(name).relative_to(root)): hashlib.sha256(Path(name).read_bytes()).hexdigest() for name in sorted(copied)},
              'tools': {str(src): hashlib.sha256(src.read_bytes()).hexdigest() for src in (Path('/usr/sbin/mkfs.ext4'), Path('/usr/sbin/e2fsck'))}}
    (a.output / 'build.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__': main()

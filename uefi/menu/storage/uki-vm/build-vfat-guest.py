#!/usr/bin/env python3
"""Build a tiny offline Linux guest for a guarded file-backed VFAT disk.

Runs inside the existing ARM64 tools container. No block device is opened by
this builder. Module loading and formatting occur only inside the isolated VM.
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


INIT = '''#!/bin/sh
export PATH=/bin:/usr/bin:/usr/sbin
fail() { echo "PAD2 VFAT VM FAIL: $*"; dmesg | tail -25; poweroff -f; while :; do sleep 1; done; }
mount -t proc proc /proc || fail proc
mount -t sysfs sysfs /sys || fail sysfs
mount -t devtmpfs devtmpfs /dev || fail devtmpfs
echo "PAD2 VFAT VM KERNEL"
uname -a
insmod /virtio_mmio.ko || fail "provided virtual transport module refused"
i=0
while [ ! -b /dev/vda ] && [ "$i" -lt 50 ]; do sleep 0.1; i=$((i+1)); done
[ -b /dev/vda ] || fail "virtual disk absent"
[ "$(cat /sys/block/vda/serial)" = "PAD2_VFAT_ONLY" ] || fail "wrong disk serial"
[ "$(cat /sys/block/vda/size)" = "1048576" ] || fail "wrong disk extent"
[ "$(cat /sys/block/vda/queue/logical_block_size)" = "4096" ] || fail "wrong sector size"
echo "PAD2 VFAT VM DISK IDENTITY PASS"
mkfs.fat -F 32 -S 4096 -s 1 -n PAD2VFAT /dev/vda || fail format
mount -t vfat -o rw,flush /dev/vda /esp || fail mount
echo "PAD2 VFAT VM MOUNT PASS"
echo "kernel and filesystem probe" > /esp/PROBE.TXT || fail write
sync
umount /esp || fail unmount
echo "PAD2 VFAT VM PROBE PASS"
poweroff -f
while :; do sleep 1; done
'''


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--module', type=Path, required=True)
    p.add_argument('--repo', type=Path, default=Path('/work/caihong-boot'))
    p.add_argument('--suite', action='store_true')
    p.add_argument('--fixture', type=Path)
    p.add_argument('--linux-uki', type=Path)
    p.add_argument('--writer-sanitizers', choices=('address,undefined', 'undefined'), default='undefined')
    p.add_argument('--crash-suite', action='store_true')
    a = p.parse_args()
    a.output.mkdir(parents=True, exist_ok=False)
    root = a.output / 'root'
    for folder in ('bin', 'usr/bin', 'usr/sbin', 'proc', 'sys', 'dev', 'run', 'tmp', 'esp', 'etc'):
        (root / folder).mkdir(parents=True, exist_ok=True)
    shutil.copyfile('/usr/bin/busybox', root / 'bin/busybox')
    (root / 'bin/busybox').chmod(0o755)
    for name in ('sh', 'mount', 'umount', 'insmod', 'cat', 'sleep', 'poweroff', 'dmesg', 'tail', 'uname', 'sync', 'mkdir', 'grep'):
        (root / 'bin' / name).symlink_to('busybox')
    shutil.copyfile(a.module, root / 'virtio_mmio.ko')
    queue = [(Path('/usr/sbin/mkfs.fat'), root / 'usr/sbin/mkfs.fat')]
    if a.suite:
        if not a.fixture or not a.linux_uki:
            p.error('--suite requires --fixture and --linux-uki')
        app = root / 'app'
        app.mkdir()
        source = a.repo / 'uefi/menu/storage'
        for name in ('publish-uki-offline.py', 'publish-uki-files.py', 'managed-entries.py', 'verify-uki.py'):
            shutil.copyfile(source / name, app / name)
        shutil.copyfile(source / 'uki-vm/guest-vfat-suite.py', app / 'guest-vfat-suite.py')
        shutil.copyfile(source / 'uki-vm/guest-vfat-crash.py', app / 'guest-vfat-crash.py')
        writer_source = source / ('uki-vm/writer-cut-wrapper.c' if a.crash_suite else 'boot-store-tool.c')
        subprocess.run(['clang', '-I', str(source), '-fsanitize=' + a.writer_sanitizers, '-fno-sanitize-recover=all', '-g', str(writer_source),
                        '-o', str(app / 'writer')], check=True)
        inputs = {}
        for name, path, dest, release in (('fixture', a.fixture, 'FIXTURE.EFI', 'vm-protocol-fixture'),
                                          ('large', a.linux_uki, 'REAL-LINUX.EFI', '7.3.0-camerapm')):
            shutil.copyfile(path, app / dest)
            inputs[name] = {'file': dest, 'sha256': hashlib.sha256(path.read_bytes()).hexdigest(),
                            'bytes': path.stat().st_size, 'release': release}
        (app / 'inputs.json').write_text(json.dumps(inputs, indent=2) + '\n')
        shutil.copytree('/usr/lib/python3.13', root / 'usr/lib/python3.13',
                        ignore=shutil.ignore_patterns('__pycache__', 'test', 'idlelib', 'tkinter', 'turtledemo'))
        queue += [(Path('/usr/bin/python3.13'), root / 'usr/bin/python3.13'),
                  (Path('/usr/sbin/fsck.fat'), root / 'usr/sbin/fsck.fat'), (app / 'writer', app / 'writer')]
        queue += [(file, file) for file in (root / 'usr/lib/python3.13').rglob('*.so')]
        (root / 'etc/passwd').write_text('root:x:0:0:root:/root:/bin/sh\n')
        (root / 'etc/nsswitch.conf').write_text('passwd: files\ngroup: files\nhosts: files\n')
    # Copy the formatter and its ordinary dynamic dependencies to private RAM.
    copied = set()
    while queue:
        source, dest = queue.pop()
        if str(dest) in copied:
            continue
        copied.add(str(dest))
        dest.parent.mkdir(parents=True, exist_ok=True)
        if source != dest:
            shutil.copyfile(source, dest)
            dest.chmod(source.stat().st_mode & 0o777)
        run = subprocess.run(['ldd', str(source)], capture_output=True, text=True)
        for line in run.stdout.splitlines():
            match = re.search(r'(?:=>\s*)?(/[^\s]+)', line)
            if match:
                dependency = Path(match.group(1))
                queue.append((dependency, root / str(dependency).lstrip('/')))
    init = INIT
    if a.suite:
        init = INIT.split('echo "PAD2 VFAT VM MOUNT PASS"')[0] + '''echo "PAD2 VFAT VM MOUNT PASS"
/usr/bin/python3.13 /app/guest-vfat-suite.py || fail "publication suite"
poweroff -f
while :; do sleep 1; done
'''
    if a.crash_suite:
        if not a.suite:
            p.error('--crash-suite requires --suite')
        init = INIT.split('mkfs.fat -F 32')[0] + '''if grep -q 'pad2.vfat.recover=1' /proc/cmdline; then
  /usr/bin/python3.13 /app/guest-vfat-crash.py || fail "read-only recovery"
else
  mkfs.fat -F 32 -S 4096 -s 1 -n PAD2VFAT /dev/vda || fail format
  mount -t vfat -o rw,flush /dev/vda /esp || fail mount
  /usr/bin/python3.13 /app/guest-vfat-crash.py || fail "observed cut preparation"
fi
poweroff -f
while :; do sleep 1; done
'''
    (root / 'init').write_text(init)
    (root / 'init').chmod(0o755)
    spec = importlib.util.spec_from_file_location('cpio', a.repo / 'repro/cpio.py')
    cpio = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(cpio)
    entries = []
    for ino, file in enumerate(sorted(root.rglob('*')), 1):
        s = file.lstat()
        data = os.readlink(file).encode() if file.is_symlink() else file.read_bytes() if file.is_file() else b''
        fields = [ino, s.st_mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, 0, 0]
        entries.append((file.relative_to(root).as_posix(), fields, data))
    entries.append(('dev/console', [len(entries)+1, stat.S_IFCHR | 0o600, 0, 0, 1, 0, 0, 0, 0, 5, 1, 0, 0], b''))
    payload = gzip.compress(cpio.pack(entries), compresslevel=6, mtime=0)
    (a.output / 'guest.cpio.gz').write_bytes(payload)
    (a.output / 'build.json').write_text(json.dumps({'status': 'BUILT; NOT BOOTED',
        'module_sha256': hashlib.sha256(a.module.read_bytes()).hexdigest(), 'module_changed_by_builder': False,
        'suite': a.suite,
        'crash_suite': a.crash_suite,
        'writer_sanitizers': a.writer_sanitizers if a.suite else None,
        'initramfs_sha256': hashlib.sha256(payload).hexdigest(), 'scope': __doc__}, indent=2) + '\n')
    print('Built guarded VM probe; original module unchanged')


if __name__ == '__main__':
    main()

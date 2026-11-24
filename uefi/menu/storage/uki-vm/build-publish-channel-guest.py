#!/usr/bin/env python3
"""Build a retained-kernel update test guest; FAT mode requires a guarded VM disk."""
import argparse
import gzip
import hashlib
import importlib.util
import json
import os
import re
from pathlib import Path
import shutil
import stat
import subprocess


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--base-root', type=Path, required=True); p.add_argument('--output', type=Path, required=True)
    p.add_argument('--repo', type=Path, default=Path('/work/caihong-boot'))
    p.add_argument('--suite', choices=('channel', 'index', 'indexed-channel', 'phases', 'phased-publication', 'phased-vfat', 'namespace-publication', 'namespace-vfat', 'namespace-relay'), default='channel')
    p.add_argument('--phase-image', type=Path); p.add_argument('--phase-image-sha256'); p.add_argument('--phase-release')
    a = p.parse_args(); a.output.mkdir(parents=True, exist_ok=False); root = a.output / 'root'
    if a.phase_image:
        assert a.suite in ('phased-publication', 'phased-vfat', 'namespace-publication', 'namespace-vfat') and a.phase_release and re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9._+-]{0,62}', a.phase_release)
        assert a.phase_image_sha256 and hashlib.sha256(a.phase_image.read_bytes()).hexdigest() == a.phase_image_sha256
    else: assert a.phase_image_sha256 is None and a.phase_release is None
    shutil.copytree(a.base_root, root, symlinks=True); shutil.rmtree(root / 'app'); (root / 'app').mkdir()
    for name in ('writer', 'FIXTURE.EFI'): shutil.copyfile(a.base_root / 'app' / name, root / 'app' / name)
    if a.phase_image: shutil.copyfile(a.phase_image, root / 'app/FIXTURE.EFI')
    (root / 'app/writer').chmod(0o755)
    source = a.repo / 'uefi/menu/storage'
    for name in ('publish-channel.py', 'test-publish-channel.py', 'publish-intent.py', 'update-journal.py', 'publish-uki-offline.py', 'publish-uki-files.py', 'managed-entries.py', 'verify-uki.py'):
        shutil.copyfile(source / name, root / 'app' / name)
    if a.suite in ('index', 'indexed-channel', 'phases', 'phased-publication', 'phased-vfat', 'namespace-publication', 'namespace-vfat', 'namespace-relay'):
        for name in ('update-index.py', 'test-update-index.py'): shutil.copyfile(source / name, root / 'app' / name)
    if a.suite in ('phases', 'phased-publication', 'phased-vfat', 'namespace-publication', 'namespace-vfat', 'namespace-relay'):
        for name in ('update-phases.py', 'phase-protocol.py', 'test-update-phases.py', 'test-phased-publication.py'): shutil.copyfile(source / name, root / 'app' / name)
    native_build = None
    if a.suite in ('namespace-publication', 'namespace-vfat', 'namespace-relay'):
        shutil.copyfile(source/'uki-vm/namespace-relay-worker.py',root/'app/namespace-relay-worker.py')
        shutil.copyfile(source/'uki-vm/test-namespace-relay.py',root/'app/test-namespace-relay.py')
        command=['clang','-fPIC','-shared','-shared-libsan','-fsanitize=undefined','-fno-sanitize-recover=all','-g','-Wall','-Wextra','-Werror','-Wno-unused-function','-Wl,-z,defs','-Wl,-rpath,/usr/lib/llvm-19/lib/clang/19/lib/linux',str(source/'uki-vm/namespace-relay-vm.c'),'-o',str(root/'app/namespace-relay.so')]
        subprocess.run(command,check=True);queue=[root/'app/namespace-relay.so'];done=set()
        while queue:
            item=queue.pop()
            if item in done:continue
            done.add(item)
            linked=subprocess.run(['ldd',str(item)],text=True,capture_output=True,check=True)
            for line in linked.stdout.splitlines():
                match=re.search(r'(?:=>\s*)?(/[^\s]+)',line)
                if match:
                    src=Path(match.group(1));dest=root/src.relative_to('/');dest.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(src,dest);queue.append(src)
        native_build={'command':command,'library_sha256':hashlib.sha256((root/'app/namespace-relay.so').read_bytes()).hexdigest(),'source_sha256':{n:hashlib.sha256((source/n).read_bytes()).hexdigest() for n in ('Pad2NamespaceRelay.h','Pad2LinuxNamespaceSupervisor.h','uki-vm/namespace-relay-vm.c')}}
    writer_sha = hashlib.sha256((root / 'app/writer').read_bytes()).hexdigest()
    init = '''#!/bin/sh
export PATH=/bin:/usr/bin:/usr/sbin
fail() { echo "PAD2 CHANNEL VM FAIL: $*"; poweroff -f; while :; do sleep 1; done; }
mount -t proc proc /proc || fail proc
mount -t sysfs sysfs /sys || fail sysfs
mount -t devtmpfs devtmpfs /dev || fail devtmpfs
mkdir -p /dev/shm || fail mkdir
mount -t tmpfs -o mode=0700 tmpfs /dev/shm || fail tmpfs
/usr/bin/python3.13 -c 'import os; from pathlib import Path; assert os.uname().release == "7.3.0-camerapm"; assert Path("/proc/device-tree/model").read_bytes().rstrip(bytes([0])) == b"linux,dummy-virt"' || fail identity
/usr/bin/python3.13 /app/test-publish-channel.py --pid-namespace-probe --image /app/FIXTURE.EFI --writer /app/writer --writer-sha256 WRITERHASH --output /tmp/channel-tests || fail tests
/usr/bin/python3.13 -c 'from pathlib import Path; print("PAD2_CHANNEL_VM_RESULT " + Path("/tmp/channel-tests/result.json").read_text().replace("\\n", ""), flush=True)' || fail report
poweroff -f
while :; do sleep 1; done
'''.replace('WRITERHASH', writer_sha)
    if a.suite == 'indexed-channel':
        init = init.replace('--pid-namespace-probe --image', '--with-index --pid-namespace-probe --image')
    if a.suite == 'index':
        begin = init.index('/usr/bin/python3.13 /app/test-publish-channel.py')
        end = init.index('poweroff -f\nwhile :;', begin)
        init = init[:begin] + '''/usr/bin/python3.13 /app/test-update-index.py --output /tmp/index-tests || fail tests
/usr/bin/python3.13 -c 'from pathlib import Path; print("PAD2_INDEX_VM_RESULT " + Path("/tmp/index-tests/result.json").read_text().replace("\\n", ""), flush=True)' || fail report
''' + init[end:]
    if a.suite in ('phases', 'phased-publication', 'phased-vfat', 'namespace-publication', 'namespace-vfat', 'namespace-relay'):
        begin = init.index('/usr/bin/python3.13 /app/test-publish-channel.py')
        end = init.index('poweroff -f\nwhile :;', begin)
        if a.suite == 'phases':
            command = '/usr/bin/python3.13 /app/test-update-phases.py --output /tmp/phase-tests'
            result_file, marker = '/tmp/phase-tests/result.json', 'PAD2_PHASE_VM_RESULT '
            extra = ''
        elif a.suite == 'namespace-relay':
            command='/usr/bin/python3.13 /app/test-namespace-relay.py'
            result_file,marker='/tmp/relay-faults/result.json','PAD2_RELAY_VM_RESULT '
            extra=''
        else:
            command = '/usr/bin/python3.13 /app/test-phased-publication.py --image /app/FIXTURE.EFI --writer /app/writer --writer-sha256 ' + writer_sha + ' --output /tmp/phased-publication-tests'
            if a.phase_image: command += ' --release ' + a.phase_release + ' --modes normal --checkpoint-timeout 60 --progress'
            if a.suite in ('namespace-publication', 'namespace-vfat', 'namespace-relay'): command += ' --namespace-relay /app/namespace-relay.so'
            result_file, marker = '/tmp/phased-publication-tests/result.json', 'PAD2_PHASED_PUBLICATION_VM_RESULT '
            extra = ''
            if a.suite in ('phased-vfat', 'namespace-vfat'):
                assert hashlib.sha256((root/'virtio_mmio.ko').read_bytes()).hexdigest() == 'bf2d43cf3e3c0978a578e81d701dfa9e0140d2dc000eaa9dd3aae9477e6aff9b'
                extra = '''insmod /virtio_mmio.ko || fail transport
i=0
while [ ! -b /dev/vda ] && [ "$i" -lt 50 ]; do sleep 0.1; i=$((i+1)); done
[ "$(cat /sys/block/vda/serial)" = "PAD2_VFAT_ONLY" ] || fail serial
[ "$(cat /sys/block/vda/size)" = "1048576" ] || fail size
[ "$(cat /sys/block/vda/queue/logical_block_size)" = "4096" ] || fail sector
mkfs.fat -F 32 -S 4096 -s 1 /dev/vda || fail format
mount -t vfat -o rw,flush,nosuid,nodev,noexec /dev/vda /esp || fail mount
'''
                command += ' --publication-root /esp'
        report = '/usr/bin/python3.13 -c \'from pathlib import Path; print("' + marker + '" + Path("' + result_file + '").read_text().replace("\\n", ""), flush=True)\' || fail report\n'
        tail = ''
        if a.suite in ('phased-vfat', 'namespace-vfat'):
            tail = 'umount /esp || fail unmount\nfsck.fat -n /dev/vda || fail final-fat-check\n'
        init = init[:begin] + extra + command + ' || fail tests\n' + report + tail + init[end:]
    (root / 'init').write_text(init); (root / 'init').chmod(0o755)
    spec = importlib.util.spec_from_file_location('cpio', a.repo / 'repro/cpio.py')
    cpio = importlib.util.module_from_spec(spec); spec.loader.exec_module(cpio)
    entries = []
    for ino, path in enumerate(sorted(root.rglob('*')), 1):
        s = path.lstat(); data = os.readlink(path).encode() if path.is_symlink() else path.read_bytes() if path.is_file() else b''
        entries.append((path.relative_to(root).as_posix(), [ino, s.st_mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, 0, 0], data))
    entries.append(('dev/console', [len(entries)+1, stat.S_IFCHR | 0o600, 0, 0, 1, 0, 0, 0, 0, 5, 1, 0, 0], b''))
    payload = gzip.compress(cpio.pack(entries), compresslevel=6, mtime=0)
    (a.output / 'guest.cpio.gz').write_bytes(payload)
    (a.output / 'build.json').write_text(json.dumps({'status': 'BUILT; NOT BOOTED', 'scope': __doc__,
        'initramfs_sha256': hashlib.sha256(payload).hexdigest(), 'writer_sha256': writer_sha, 'suite': a.suite,
        'publication_image': {'sha256': hashlib.sha256((root/'app/FIXTURE.EFI').read_bytes()).hexdigest(), 'bytes': (root/'app/FIXTURE.EFI').stat().st_size, 'release': a.phase_release or 'vm-protocol-fixture'},
        'native_relay': native_build,
        'source_sha256': {f.name: hashlib.sha256(f.read_bytes()).hexdigest() for f in sorted((root / 'app').glob('*.py'))}}, indent=2) + '\n')
    print('Diskless channel guest built')


if __name__ == '__main__': main()

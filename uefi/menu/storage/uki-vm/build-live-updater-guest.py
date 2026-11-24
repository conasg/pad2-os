#!/usr/bin/env python3
"""Build the native-owner end-to-end updater VM, including a source manifest."""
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
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--output',type=Path,required=True)
    p.add_argument('--real-image',type=Path);p.add_argument('--release-native',action='store_true');a=p.parse_args()
    repo=Path('/work/caihong-boot');source=repo/'uefi/menu/storage';a.output.mkdir(exist_ok=False);root=a.output/'root'
    shutil.copytree('/tmp/pad2-normal-cleanup-guest-r1/root',root,symlinks=True)
    shutil.rmtree(root/'app',ignore_errors=True);(root/'app').mkdir()
    for path in source.glob('*.py'):shutil.copyfile(path,root/'app'/path.name)
    shutil.copyfile(source/'uki-vm/test-live-updater.py',root/'app/test-live-updater.py')
    for name in ('writer','FIXTURE.EFI'):shutil.copyfile(Path('/tmp/pad2-vfat-intent-guest-r2/root/app')/name,root/'app'/name)
    if a.real_image:
        assert a.real_image.is_file() and not a.real_image.is_symlink() and hashlib.sha256(a.real_image.read_bytes()).hexdigest()=='c1b7fdcf136d3a4c23abd0f8395302b133fb84a2390cad24d2089b5900c90177'
        shutil.copyfile(a.real_image,root/'app/FIXTURE.EFI')
    approval={'release':'7.3.0-camerapm' if a.real_image else 'vm-protocol-fixture','image_sha256':hashlib.sha256((root/'app/FIXTURE.EFI').read_bytes()).hexdigest(),'full_size':bool(a.real_image),'preflight':a.release_native}
    (root/'approval.json').write_text(json.dumps(approval)+'\n')
    (root/'app/writer').chmod(0o755)
    writer_command=None
    if a.release_native:
        writer_command=['clang','-O2','-Wall','-Wextra','-Werror','-Wno-unused-function',str(source/'boot-store-tool.c'),'-o',str(root/'app/writer')]
        subprocess.run(writer_command,check=True);(root/'app/writer').chmod(0o555)
    shutil.copyfile(source/'inspect-esp-mounts.py',root/'mount-guard.py');(root/'mount-guard.py').chmod(0o444)
    shutil.copyfile(repo/'build/uefi-next-20261114/kernel-update-review-20261115/normal-cleanup-vm-r1/fixture.json',root/'fixture.json')
    command=['clang','-fPIC','-shared','-shared-libsan','-fsanitize=undefined','-fno-sanitize-recover=all','-g','-Wall','-Wextra','-Werror','-Wno-unused-function','-Wl,-z,defs','-Wl,-rpath,/usr/lib/llvm-19/lib/clang/19/lib/linux',str(source/'linux-update-native.c'),'-lcrypto','-o',str(root/'app/native.so')]
    if a.release_native:
        command=[v for v in command if v not in ('-shared-libsan','-fsanitize=undefined','-fno-sanitize-recover=all','-Wl,-rpath,/usr/lib/llvm-19/lib/clang/19/lib/linux')];command.insert(1,'-O2')
    subprocess.run(command,check=True)
    (root/'app/native.so').chmod(0o555)
    for path in (root/'app').glob('*.py'):path.chmod(0o444)
    queue=[(root/'app/native.so',root/'app/native.so')]
    for name in ('mkfs.ext4','mkfs.fat','blockdev'):
        src=Path('/usr/sbin')/name;queue.append((src,root/src.relative_to('/')))
    done=set()
    while queue:
        src,dest=queue.pop()
        if dest in done:continue
        done.add(dest);dest.parent.mkdir(parents=True,exist_ok=True)
        if src!=dest:shutil.copyfile(src,dest);dest.chmod(src.stat().st_mode&0o777)
        linked=subprocess.run(['ldd',str(src)],capture_output=True,text=True,check=True)
        for line in linked.stdout.splitlines():
            match=re.search(r'(?:=>\s*)?(/[^\s]+)',line)
            if match:
                dep=Path(match.group(1));queue.append((dep,root/dep.relative_to('/')))
    hashes={('/'+str(path.relative_to(root))):hashlib.sha256(path.read_bytes()).hexdigest() for path in (list((root/'app').glob('*.py'))+[root/'app/native.so',root/'app/writer',root/'mount-guard.py',root/'fsck.fat',root/'usr/bin/python3'])}
    (root/'helper-hashes.json').write_text(json.dumps(hashes,indent=2)+'\n')
    init='''#!/bin/sh
export PATH=/bin:/usr/bin:/usr/sbin
fail() { echo "PAD2 LIVE UPDATER VM FAIL: $*"; poweroff -f; while :; do sleep 1; done; }
mount -t proc proc /proc || fail proc
mount -t sysfs sysfs /sys || fail sysfs
mount -t devtmpfs devtmpfs /dev || fail devtmpfs
insmod /virtio_mmio.ko || fail transport
i=0
while [ ! -b /dev/vdb ] && [ "$i" -lt 50 ]; do sleep 0.1; i=$((i+1)); done
/usr/bin/python3 -I /app/test-live-updater.py || fail integration
poweroff -f
while :; do sleep 1; done
'''
    (root/'init').write_text(init);(root/'init').chmod(0o755)
    spec=importlib.util.spec_from_file_location('cpio',repo/'repro/cpio.py');cpio=importlib.util.module_from_spec(spec);spec.loader.exec_module(cpio)
    entries=[]
    for ino,path in enumerate(sorted(root.rglob('*')),1):
        s=path.lstat();data=os.readlink(path).encode() if path.is_symlink() else path.read_bytes() if path.is_file() else b''
        entries.append((path.relative_to(root).as_posix(),[ino,s.st_mode,0,0,1,0,len(data),0,0,0,0,0,0],data))
    entries.append(('dev/console',[len(entries)+1,stat.S_IFCHR|0o600,0,0,1,0,0,0,0,5,1,0,0],b''))
    raw=gzip.compress(cpio.pack(entries),compresslevel=6,mtime=0);(a.output/'guest.cpio.gz').write_bytes(raw)
    (a.output/'build.json').write_text(json.dumps({'status':'BUILT; NOT BOOTED','command':command,'writer_command':writer_command,'approval':approval,'initramfs_sha256':hashlib.sha256(raw).hexdigest(),'helper_hashes':hashes,'sources':{f.name:hashlib.sha256(f.read_bytes()).hexdigest() for f in list(source.glob('*.h'))+[source/'linux-update-native.c',source/'boot-store-tool.c',source/'uki-vm/test-live-updater.py',Path(__file__)]}},indent=2)+'\n')
    print('Native live updater guest built',flush=True)


if __name__=='__main__':main()

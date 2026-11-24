#!/usr/bin/env python3
"""Build offline native write-access probe; no block device or tablet access."""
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
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--base-root',type=Path,required=True);p.add_argument('--output',type=Path,required=True)
    p.add_argument('--repo',type=Path,default=Path('/work/caihong-boot'));a=p.parse_args()
    a.output.mkdir(exist_ok=False);root=a.output/'root';shutil.copytree(a.base_root,root,symlinks=True)
    source=a.repo/'uefi/menu/storage';probe=source/'uki-vm/probe-write-access.c'
    command=['clang','-pthread','-fsanitize=undefined','-fno-sanitize-recover=all','-g','-Wall','-Wextra','-Werror','-Wno-unused-function',str(probe),'-lcrypto','-o',str(root/'write-access-probe')]
    subprocess.run(command,check=True)
    subprocess.run(['clang','-pthread','-fsanitize=address,undefined','-fno-sanitize-recover=all','-g','-Wall','-Wextra','-Werror','-Wno-unused-function',str(probe),'-lcrypto','-o',str(a.output/'probe-asan-compile-only')],check=True)
    queue=[root/'write-access-probe'];done=set()
    while queue:
        item=queue.pop()
        if item in done:continue
        done.add(item);linked=subprocess.run(['ldd',str(item)],capture_output=True,text=True,check=True)
        for line in linked.stdout.splitlines():
            match=re.search(r'(?:=>\s*)?(/[^\s]+)',line)
            if match:
                src=Path(match.group(1));dest=root/src.relative_to('/')
                dest.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(src,dest);queue.append(src)
    shutil.copyfile(source/'inspect-esp-mounts.py',root/'mount-guard.py');(root/'mount-guard.py').chmod(0o444)
    h=lambda path:hashlib.sha256(path.read_bytes()).hexdigest()
    assert h(root/'virtio_mmio.ko')=='bf2d43cf3e3c0978a578e81d701dfa9e0140d2dc000eaa9dd3aae9477e6aff9b'
    assert h(root/'fsck.fat')=='2d683277fec9e27db145ebb65cc1f15695e6a395a9e238c693a1083b7bf75ad7'
    init='''#!/bin/sh
export PATH=/bin:/usr/bin:/usr/sbin
fail() { echo "PAD2 WRITE ACCESS VM FAIL: $*"; poweroff -f; while :; do sleep 1; done; }
mount -t proc proc /proc || fail proc
mount -t sysfs sysfs /sys || fail sysfs
mount -t devtmpfs devtmpfs /dev || fail devtmpfs
insmod /virtio_mmio.ko || fail module
i=0
while [ ! -b /dev/vda1 ] && [ "$i" -lt 50 ]; do sleep 0.1; i=$((i+1)); done
[ "$(cat /sys/block/vda/serial)" = "PAD2_IDENTITY_ONLY" ] || fail serial
[ "$(cat /sys/block/vda/queue/logical_block_size)" = "4096" ] || fail sector
/write-access-probe GUARDSHA FSCKSHA || fail probe
poweroff -f
while :; do sleep 1; done
'''.replace('GUARDSHA',h(root/'mount-guard.py')).replace('FSCKSHA',h(root/'fsck.fat'))
    (root/'init').write_text(init);(root/'init').chmod(0o755)
    sources={};pending=[probe]
    while pending:
        file=pending.pop().resolve()
        if file in sources:continue
        sources[file]=h(file)
        pending += [(file.parent/name).resolve() for name in re.findall(r'^#include "([^"]+)"',file.read_text(),re.M)]
    snapshot=a.output/'executed-source'
    for file in sources:
        target=snapshot/file.relative_to(source);target.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(file,target)
    spec=importlib.util.spec_from_file_location('cpio',a.repo/'repro/cpio.py');cpio=importlib.util.module_from_spec(spec);spec.loader.exec_module(cpio)
    entries=[]
    for ino,f in enumerate(sorted(root.rglob('*')),1):
        mode=f.lstat().st_mode;data=os.readlink(f).encode() if f.is_symlink() else f.read_bytes() if f.is_file() else b''
        entries.append((f.relative_to(root).as_posix(),[ino,mode,0,0,1,0,len(data),0,0,0,0,0,0],data))
    entries.append(('dev/console',[len(entries)+1,stat.S_IFCHR|0o600,0,0,1,0,0,0,0,5,1,0,0],b''))
    payload=gzip.compress(cpio.pack(entries),mtime=0);(a.output/'guest.cpio.gz').write_bytes(payload)
    report={'status':'BUILT; NOT BOOTED','compile_command':command,'compiler':subprocess.check_output(['clang','--version'],text=True),'initramfs_sha256':h(a.output/'guest.cpio.gz'),'probe_sha256':h(root/'write-access-probe'),'asan_compile_only_sha256':h(a.output/'probe-asan-compile-only'),'guard_sha256':h(root/'mount-guard.py'),'fsck_sha256':h(root/'fsck.fat'),'source_sha256':{str(k.relative_to(source)):v for k,v in sources.items()},'scope':__doc__}
    (a.output/'build.json').write_text(json.dumps(report,indent=2)+'\n');print('Native write-access guest built',flush=True)


if __name__=='__main__':main()

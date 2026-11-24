#!/usr/bin/env python3
"""Run a guarded, disposable native publication VM; never opens tablet devices."""
import argparse
import hashlib
import json
from pathlib import Path
import stat
import subprocess
import time


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('kernel','initramfs','base-disk','output'):p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--timeout',type=int,default=600);a=p.parse_args()
    kernel,initrd,disk,out=map(lambda x:x.resolve(),(a.kernel,a.initramfs,a.base_disk,a.output));h=lambda p:hashlib.sha256(p.read_bytes()).hexdigest()
    assert stat.S_ISREG(disk.stat().st_mode) and h(disk)=='62df3a96c28203c2bd2d1392e9077a5cbfb7de787cae800551e6ba890143d033'
    assert h(kernel)=='4cd2b6b49271f19b20f1a994273acbb709a0c759bf93b52024fd1d239a3d71b8'
    out.mkdir(parents=True,exist_ok=False);overlay=out/'overlay.qcow2';state=out/'state-ext4.img'
    subprocess.run(['qemu-img','create','-f','qcow2','-F','raw','-b',str(disk),str(overlay)],check=True,capture_output=True)
    with state.open('xb') as f:f.truncate(128*1024*1024)
    command=['qemu-system-aarch64','-machine','virt,accel=tcg,gic-version=3','-cpu','cortex-a72','-m','1536','-smp','2','-nographic','-monitor','none','-nic','none','-no-reboot','-kernel',str(kernel),'-initrd',str(initrd),'-append','console=ttyAMA0 earlycon=pl011,0x09000000 rdinit=/init panic=-1 loglevel=5 nokaslr','-drive','if=none,format=qcow2,file='+str(overlay)+',id=identity','-device','virtio-blk-device,drive=identity,serial=PAD2_IDENTITY_ONLY,logical_block_size=4096,physical_block_size=4096','-drive','if=none,format=raw,file='+str(state)+',id=state','-device','virtio-blk-device,drive=state,serial=PAD2_UPDATE_STATE']
    (out/'command.json').write_text(json.dumps(command,indent=2)+'\n');start=time.monotonic()
    with (out/'boot.log').open('xb') as log:r=subprocess.run(command,stdout=log,stderr=subprocess.STDOUT,timeout=a.timeout)
    text=(out/'boot.log').read_text(errors='replace');assert h(disk)=='62df3a96c28203c2bd2d1392e9077a5cbfb7de787cae800551e6ba890143d033'
    if r.returncode or 'PAD2 LIVE UPDATER VM FAIL' in text:raise RuntimeError(text[-10000:])
    marker='PAD2_LIVE_UPDATER_RESULT ';guest=json.loads(next(line[len(marker):] for line in text.splitlines() if line.startswith(marker)))
    assert guest['status']=='PASS' and guest['count']==len(guest['cases'])
    (out/'result.json').write_text(json.dumps({'status':'PASS','guest':guest,'seconds':time.monotonic()-start,'initramfs_sha256':h(initrd),'backing_unchanged':True,'state_disk_sha256':h(state),'scope':__doc__},indent=2)+'\n');print('Native end-to-end updater VM PASS',flush=True)


if __name__=='__main__':main()

#!/usr/bin/env python3
"""Run native access transitions on an owned overlay of a pinned virtual disk."""
import argparse
import hashlib
import json
from pathlib import Path
import stat
import subprocess
import time


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--kernel',type=Path,required=True);p.add_argument('--initramfs',type=Path,required=True)
    p.add_argument('--base-disk',type=Path,required=True);p.add_argument('--output',type=Path,required=True)
    p.add_argument('--timeout',type=int,default=600);a=p.parse_args()
    kernel,initrd,disk,out=map(lambda x:x.resolve(),(a.kernel,a.initramfs,a.base_disk,a.output))
    h=lambda path:hashlib.sha256(path.read_bytes()).hexdigest()
    assert stat.S_ISREG(disk.stat().st_mode) and h(disk)=='62df3a96c28203c2bd2d1392e9077a5cbfb7de787cae800551e6ba890143d033'
    before=h(disk);assert h(kernel)=='4cd2b6b49271f19b20f1a994273acbb709a0c759bf93b52024fd1d239a3d71b8'
    out.mkdir(parents=True,exist_ok=False);overlay=out/'overlay.qcow2'
    subprocess.run(['qemu-img','create','-f','qcow2','-F','raw','-b',str(disk),str(overlay)],capture_output=True,check=True)
    command=['qemu-system-aarch64','-machine','virt,accel=tcg,gic-version=3','-cpu','cortex-a72','-m','1536','-smp','2','-nographic','-monitor','none','-nic','none','-no-reboot','-kernel',str(kernel),'-initrd',str(initrd),'-append','console=ttyAMA0 earlycon=pl011,0x09000000 rdinit=/init panic=-1 loglevel=5 nokaslr','-drive','if=none,format=qcow2,file='+str(overlay)+',id=identity','-device','virtio-blk-device,drive=identity,serial=PAD2_IDENTITY_ONLY,logical_block_size=4096,physical_block_size=4096']
    (out/'command.json').write_text(json.dumps(command,indent=2)+'\n');started=time.monotonic()
    with (out/'boot.log').open('xb') as log:run=subprocess.run(command,stdout=log,stderr=subprocess.STDOUT,timeout=a.timeout)
    text=(out/'boot.log').read_text(errors='replace')
    compare=subprocess.run(['qemu-img','compare','-f','qcow2','-F','raw',str(overlay),str(disk)],capture_output=True,text=True)
    (out/'logical-compare.log').write_text(compare.stdout+compare.stderr)
    if run.returncode or 'PAD2 WRITE ACCESS VM FAIL' in text or compare.returncode or h(disk)!=before:raise RuntimeError(text[-8000:])
    marker='PAD2_WRITE_ACCESS_RESULT ';guest=json.loads(next(line[len(marker):] for line in text.splitlines() if line.startswith(marker)))
    assert guest['status']=='PASS' and guest['cases']==24 and text.count('PAD2 WRITE ACCESS CASE ')==24
    report={'status':'PASS','guest':guest,'seconds':time.monotonic()-started,'kernel_sha256':h(kernel),'initramfs_sha256':h(initrd),'backing_disk_sha256_before_and_after':before,'backing_unchanged':True,'overlay_logically_unchanged':True,'scope':__doc__}
    (out/'result.json').write_text(json.dumps(report,indent=2)+'\n');print('24 native write-access VM cases PASS; backing and logical disk unchanged',flush=True)


if __name__=='__main__':main()

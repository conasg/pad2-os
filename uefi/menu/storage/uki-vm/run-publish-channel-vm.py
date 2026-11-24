#!/usr/bin/env python3
"""QEMU update-primitive tests; optional fresh file-backed FAT, no network/tablet."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--kernel', type=Path, required=True); p.add_argument('--initramfs', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True); p.add_argument('--timeout', type=int, default=180)
    p.add_argument('--marker', choices=('PAD2_CHANNEL_VM_RESULT ', 'PAD2_INDEX_VM_RESULT ', 'PAD2_PHASE_VM_RESULT ', 'PAD2_PHASED_PUBLICATION_VM_RESULT ', 'PAD2_RELAY_VM_RESULT '), default='PAD2_CHANNEL_VM_RESULT ')
    p.add_argument('--vfat-disk', action='store_true')
    a = p.parse_args(); kernel, initrd, out = a.kernel.resolve(), a.initramfs.resolve(), a.output.resolve()
    kernel_sha = hashlib.sha256(kernel.read_bytes()).hexdigest()
    assert kernel_sha == '4cd2b6b49271f19b20f1a994273acbb709a0c759bf93b52024fd1d239a3d71b8'
    out.mkdir(parents=True, exist_ok=False)
    cmd = ['qemu-system-aarch64', '-machine', 'virt,accel=tcg,gic-version=3', '-cpu', 'cortex-a72', '-m', '1536', '-smp', '2',
           '-nographic', '-monitor', 'none', '-nic', 'none', '-no-reboot', '-kernel', str(kernel), '-initrd', str(initrd),
           '-append', 'console=ttyAMA0 earlycon=pl011,0x09000000 rdinit=/init panic=-1 loglevel=5 nokaslr']
    disk = None
    if a.vfat_disk:
        disk = out/'scratch-fat.img'
        with disk.open('xb') as f: f.truncate(512*1024*1024)
        cmd += ['-drive', 'if=none,format=raw,cache=writeback,file='+str(disk)+',id=fat', '-device', 'virtio-blk-device,drive=fat,serial=PAD2_VFAT_ONLY,logical_block_size=4096,physical_block_size=4096']
    (out / 'command.json').write_text(json.dumps(cmd, indent=2) + '\n')
    with (out / 'boot.log').open('wb') as log:
        run = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, timeout=a.timeout)
    content = (out / 'boot.log').read_text(errors='replace'); marker = a.marker
    if run.returncode or 'PAD2 CHANNEL VM FAIL' in content: raise RuntimeError(content[-9000:])
    result = json.loads(next(line[len(marker):] for line in content.splitlines() if line.startswith(marker)))
    assert result['status'] == 'PASS' and result['count'] == len(result['cases'])
    (out / 'result.json').write_text(json.dumps({'status': 'PASS', 'scope': __doc__, 'kernel_sha256': kernel_sha,
        'initramfs_sha256': hashlib.sha256(initrd.read_bytes()).hexdigest(), 'guest': result,
        'raw_virtual_fat': a.vfat_disk, 'disk_sha256': hashlib.sha256(disk.read_bytes()).hexdigest() if disk else None}, indent=2) + '\n')
    label = {'PAD2_INDEX_VM_RESULT ': 'index', 'PAD2_PHASE_VM_RESULT ': 'phase-policy', 'PAD2_PHASED_PUBLICATION_VM_RESULT ': 'phased-publication'}.get(marker, 'channel')
    print(str(result['count']) + ' retained-kernel ' + label + ' cases PASS', flush=True)


if __name__ == '__main__': main()

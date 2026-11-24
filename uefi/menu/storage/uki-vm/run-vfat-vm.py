#!/usr/bin/env python3
"""Run retained Linux in a networkless VM with one new file-backed 4K disk.

Direct kernel boot, not an EFI or physical-tablet handoff qualification.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--kernel', type=Path, required=True)
    p.add_argument('--initramfs', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--marker', default='PAD2 VFAT VM PROBE PASS')
    p.add_argument('--timeout', type=int, default=180)
    a = p.parse_args()
    kernel = a.kernel.resolve()
    digest = hashlib.sha256(kernel.read_bytes()).hexdigest()
    if digest != '4cd2b6b49271f19b20f1a994273acbb709a0c759bf93b52024fd1d239a3d71b8':
        raise ValueError('Unreviewed test kernel')
    out = a.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    disk = out / 'scratch-fat.img'
    with disk.open('xb') as f:
        f.truncate(512 * 1024 * 1024)
    cmd = ['qemu-system-aarch64', '-machine', 'virt,accel=tcg,gic-version=3', '-cpu', 'cortex-a72',
           '-m', '1536', '-smp', '2', '-nographic', '-monitor', 'none', '-nic', 'none', '-no-reboot',
           '-kernel', str(kernel), '-initrd', str(a.initramfs.resolve()),
           '-append', 'console=ttyAMA0 earlycon=pl011,0x09000000 rdinit=/init panic=-1 loglevel=5 nokaslr',
           '-drive', 'if=none,format=raw,cache=writeback,file=' + str(disk) + ',id=esp',
           '-device', 'virtio-blk-device,drive=esp,serial=PAD2_VFAT_ONLY,logical_block_size=4096,physical_block_size=4096']
    timed_out = False
    with (out / 'boot.log').open('wb') as log:
        proc = subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT)
        try:
            rc = proc.wait(timeout=a.timeout)
        except subprocess.TimeoutExpired:
            timed_out = True
            proc.kill()
            rc = proc.wait()
    log = (out / 'boot.log').read_text(errors='replace')
    ok = rc == 0 and not timed_out and a.marker in log and 'PAD2 VFAT VM FAIL' not in log
    report = {'status': 'PASS' if ok else 'FAIL', 'kernel_sha256': digest,
              'initramfs_sha256': hashlib.sha256(a.initramfs.read_bytes()).hexdigest(),
              'command': cmd, 'returncode': rc, 'timed_out': timed_out,
              'expected_marker': a.marker, 'logical_sector_bytes': 4096,
              'disk_bytes': disk.stat().st_size, 'scope': __doc__}
    (out / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
    if a.marker == 'PAD2 VFAT VM SUITE PASS' and ok:
        guest = next(line[len('PAD2_VFAT_RESULT '):] for line in log.splitlines() if line.startswith('PAD2_VFAT_RESULT '))
        guest = json.loads(guest)
        if guest['status'] != 'PASS' or not guest['cases']:
            raise RuntimeError('Invalid guest result')
        (out / 'guest-result.json').write_text(json.dumps(guest, indent=2) + '\n')
    if not ok:
        raise RuntimeError(log[-6000:])
    print('PASS: ' + a.marker, flush=True)


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Kill only this runner's live VM after its exact barrier marker, then inspect RO.

Every case owns a new regular 512 MiB file. No host block device, network or
tablet interface. Models unclean guest shutdown; not physical UFS power loss.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import selectors
import subprocess
import time

POINTS = ('image_flushed', 'published', 'directory_flushed', 'registry-flush-1',
          'registry-flush-2', 'registry-flush-3', 'registry_committed')


def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        while data := f.read(1024 * 1024):
            h.update(data)
    return h.hexdigest()


def command(kernel, initrd, disk, point, recovering):
    args = 'console=ttyAMA0 earlycon=pl011,0x09000000 rdinit=/init panic=-1 loglevel=5 nokaslr pad2.cut=' + point
    if recovering:
        args += ' pad2.vfat.recover=1'
    return ['qemu-system-aarch64', '-machine', 'virt,accel=tcg,gic-version=3', '-cpu', 'cortex-a72',
            '-m', '1536', '-smp', '2', '-nographic', '-monitor', 'none', '-nic', 'none', '-no-reboot',
            '-kernel', str(kernel), '-initrd', str(initrd), '-append', args,
            '-drive', 'if=none,format=raw,cache=writeback,' + ('readonly=on,' if recovering else '') + 'file=' + str(disk) + ',id=esp',
            '-device', 'virtio-blk-device,drive=esp,serial=PAD2_VFAT_ONLY,logical_block_size=4096,physical_block_size=4096']


def stop_at_marker(cmd, log_path, marker, timeout):
    observed, reason, total = False, '', bytearray()
    with log_path.open('wb') as log:
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        selector = selectors.DefaultSelector()
        selector.register(proc.stdout, selectors.EVENT_READ)
        deadline = time.monotonic() + timeout
        try:
            while time.monotonic() < deadline:
                ready = selector.select(0.25)
                if ready:
                    data = os.read(proc.stdout.fileno(), 65536)
                    if data:
                        log.write(data)
                        log.flush()
                        total.extend(data)
                    if marker.encode() in total:
                        # The marker comes from the owned guest at the barrier.
                        # Confirm this exact process is still live before kill.
                        if proc.poll() is not None:
                            reason = 'VM exited before observed-stop action'
                            break
                        observed = True
                        proc.kill()
                        break
                if proc.poll() is not None:
                    reason = 'VM exited without requested barrier'
                    break
            else:
                reason = 'Timed out before requested barrier'
        finally:
            selector.close()
            if proc.poll() is None:
                proc.kill()
            rest = proc.communicate(timeout=15)[0]
            log.write(rest)
            total.extend(rest)
            rc = proc.returncode
    report = {'barrier_observed': observed, 'marker': marker, 'owned_pid': proc.pid,
              'returncode': rc, 'failure': reason, 'command': cmd}
    log_path.with_suffix('.json').write_text(json.dumps(report, indent=2) + '\n')
    if not observed or rc != -9:
        raise RuntimeError(reason + '\n' + total[-6000:].decode(errors='replace'))
    return report


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--kernel', type=Path, required=True)
    p.add_argument('--initramfs', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--points', nargs='+', choices=POINTS, default=POINTS)
    p.add_argument('--timeout', type=int, default=180)
    p.add_argument('--resume-recovery', action='store_true',
                   help='Inspect an existing observed-stop image only; never repeat its write/cut')
    a = p.parse_args()
    kernel, initrd = a.kernel.resolve(), a.initramfs.resolve()
    if digest(kernel) != '4cd2b6b49271f19b20f1a994273acbb709a0c759bf93b52024fd1d239a3d71b8':
        raise ValueError('Unreviewed test kernel')
    out = a.output.resolve()
    out.mkdir(parents=True, exist_ok=a.resume_recovery)
    results = []
    for point in a.points:
        case = out / point
        case.mkdir(exist_ok=a.resume_recovery)
        disk = case / 'scratch-fat.img'
        if a.resume_recovery and (case / 'result.json').exists():
            previous = json.loads((case / 'result.json').read_text())
            if (previous['point'] != point or previous['status'] != 'RECOVERY INVARIANTS PASS' or
                previous['disk_sha256_before_recovery'] != previous['disk_sha256_after_recovery'] or
                digest(disk) != previous['disk_sha256_after_recovery']):
                raise ValueError('Completed result no longer matches the current disk image')
            r = previous['recovery']
            results.append({'point': point, 'status': previous['status'], 'generation': r['registry']['generation'],
                            'fsck_returncode': r['fsck_returncode'], 'disk_unchanged_by_recovery': True})
            continue
        if a.resume_recovery:
            cut = json.loads((case / 'cut.json').read_text())
            if (not cut['barrier_observed'] or cut['returncode'] != -9 or
                cut['marker'] != 'PAD2 VFAT CUT READY ' + point or
                cut['command'] != command(kernel, initrd, disk, point, False) or
                not disk.is_file() or disk.is_symlink() or disk.stat().st_size != 512 * 1024 * 1024):
                raise ValueError('No matching authoritative stopped-VM image to inspect')
        else:
            with disk.open('xb') as f:
                f.truncate(512 * 1024 * 1024)
            cut = stop_at_marker(command(kernel, initrd, disk, point, False), case / 'cut.log',
                                 'PAD2 VFAT CUT READY ' + point, a.timeout)
        before = digest(disk)
        cmd = command(kernel, initrd, disk, point, True)
        (case / 'pre-recovery.json').write_text(json.dumps({'disk_sha256': before, 'command': cmd,
                                                           'resume_recovery_only': a.resume_recovery}, indent=2) + '\n')
        recovery_log = case / ('recovery-repeat.log' if a.resume_recovery else 'recovery.log')
        with recovery_log.open('wb') as log:
            run = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, timeout=a.timeout)
        text = recovery_log.read_text(errors='replace')
        # Structured output is emitted after all checks and unmount. A second
        # trailing UART marker can be lost when the VM powers off immediately.
        if run.returncode or 'PAD2_VFAT_RECOVERY ' not in text or 'PAD2 VFAT VM FAIL' in text:
            raise RuntimeError(text[-6000:])
        report = json.loads(next(line[len('PAD2_VFAT_RECOVERY '):] for line in text.splitlines()
                                 if line.startswith('PAD2_VFAT_RECOVERY ')))
        assert report['point'] == point and report['status'] == 'RECOVERY INVARIANTS PASS'
        after = digest(disk)
        assert before == after, 'Read-only recovery changed disk bytes'
        result = {'status': 'RECOVERY INVARIANTS PASS', 'point': point, 'cut': cut,
                  'recovery_repeated_on_preserved_image': a.resume_recovery,
                  'disk_sha256_before_recovery': before, 'disk_sha256_after_recovery': after,
                  'recovery': report, 'recovery_command': cmd}
        (case / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
        results.append({'point': point, 'status': result['status'], 'generation': report['registry']['generation'],
                        'fsck_returncode': report['fsck_returncode'], 'disk_unchanged_by_recovery': True})
        print(point + ': recovery invariants PASS; fsck ' + str(report['fsck_returncode']), flush=True)
    report = {'status': 'OBSERVED VM STOP/READ-ONLY RECOVERY INVARIANTS PASS',
              'kernel_sha256': digest(kernel), 'initramfs_sha256': digest(initrd), 'cases': results,
              'scope': __doc__, 'limits': 'No clean-filesystem or physical-storage guarantee; dirty/lost-cluster findings are retained in each fsck report; old OS entries are fixtures, not executed OS boots'}
    (out / 'result.json').write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()

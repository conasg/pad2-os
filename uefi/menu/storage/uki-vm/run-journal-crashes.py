#!/usr/bin/env python3
"""Abruptly stop owned QEMU guests; replay disposable copies, preserve originals.

No host block devices, network or tablet. This is not physical power-loss proof.
"""
import argparse
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess

POINTS = ('created', 'written', 'file_flushed', 'before_install', 'installed', 'directory_flushed', 'returned')


def command(kernel, initrd, disk, point, recover):
    args = 'console=ttyAMA0 earlycon=pl011,0x09000000 rdinit=/init panic=-1 loglevel=5 nokaslr pad2.cut=' + point
    if recover: args += ' pad2.journal.recover=1'
    return ['qemu-system-aarch64', '-machine', 'virt,accel=tcg,gic-version=3', '-cpu', 'cortex-a72',
            '-m', '1536', '-smp', '2', '-nographic', '-monitor', 'none', '-nic', 'none', '-no-reboot',
            '-kernel', str(kernel), '-initrd', str(initrd), '-append', args,
            '-drive', 'if=none,format=raw,cache=writeback,file=' + str(disk) + ',id=journal',
            '-device', 'virtio-blk-device,drive=journal,serial=PAD2_JOURNAL_ONLY,logical_block_size=4096,physical_block_size=4096']


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--kernel', type=Path, required=True); p.add_argument('--initramfs', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True); p.add_argument('--timeout', type=int, default=180)
    p.add_argument('--points', nargs='+', choices=POINTS, default=POINTS)
    a = p.parse_args()
    spec = importlib.util.spec_from_file_location('cuts', Path(__file__).with_name('run-vfat-crashes.py'))
    cuts = importlib.util.module_from_spec(spec); spec.loader.exec_module(cuts)
    kernel, initrd, out = a.kernel.resolve(), a.initramfs.resolve(), a.output.resolve()
    assert cuts.digest(kernel) == '4cd2b6b49271f19b20f1a994273acbb709a0c759bf93b52024fd1d239a3d71b8'
    out.mkdir(parents=True, exist_ok=False); results = []
    for point in a.points:
        case = out / point; case.mkdir(); original = case / 'preserved-crash.img'
        with original.open('xb') as f: f.truncate(128 * 1024 * 1024)
        cut = cuts.stop_at_marker(command(kernel, initrd, original, point, False), case / 'cut.log', 'PAD2 JOURNAL CUT READY ' + point, a.timeout)
        assert 'PAD2_JOURNAL_BASELINE ' in (case / 'cut.log').read_text(errors='replace')
        before = cuts.digest(original); replay = case / 'replay-copy.img'; shutil.copyfile(original, replay)
        reports = []
        for repeat in (1, 2):
            cmd = command(kernel, initrd, replay, point, True); log = case / f'recovery-{repeat}.log'
            pre = cuts.digest(replay)
            with log.open('wb') as f: result = subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, timeout=a.timeout)
            content = log.read_text(errors='replace')
            if result.returncode or 'PAD2 JOURNAL VM FAIL' in content:
                raise RuntimeError(content[-7000:])
            marker = 'PAD2_JOURNAL_RECOVERY '
            report = json.loads(next(line[len(marker):] for line in content.splitlines() if line.startswith(marker)))
            assert report['status'] == 'PERSISTENT JOURNAL RECOVERY PASS' and report['point'] == point
            if repeat == 2:
                assert report['append_result']['already_recorded'] and report['pre_replay_check']['returncode'] == 0
                assert report['before_explicit_recovery']['records'] == reports[0]['guest']['after_recovery']['records']
            reports.append({'command': cmd, 'guest': report, 'before_sha256': pre, 'after_sha256': cuts.digest(replay)})
        assert before == cuts.digest(original), 'Preserved crash image changed'
        record = {'point': point, 'status': 'PASS', 'cut': cut, 'preserved_crash_sha256': before, 'original_unchanged': True, 'recoveries': reports}
        (case / 'result.json').write_text(json.dumps(record, indent=2) + '\n'); results.append(record)
        print(point + ': abrupt cut, replay/recovery and repeat reboot PASS', flush=True)
    (out / 'result.json').write_text(json.dumps({'status': 'PERSISTENT EXT4 JOURNAL VM PASS', 'kernel_sha256': cuts.digest(kernel),
         'initramfs_sha256': cuts.digest(initrd), 'cases': results,
         'scope': __doc__, 'limits': 'Seven controlled boundaries, ext4 default ordered mode and virtual writeback disk. No physical UFS, torn sector, lost flush, journal authentication, rollback anchor, coordinator or ESP integration qualification.'}, indent=2) + '\n')


if __name__ == '__main__': main()

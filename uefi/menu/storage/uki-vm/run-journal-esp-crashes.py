#!/usr/bin/env python3
"""Preserved paired ext4/VFAT crash images, with read-only ESP recovery.

Only file-backed disposable guests; no host block or tablet interface.
"""
import argparse
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess

POINTS = ('intent_ack', 'directory_flushed', 'registry_committed')


def load(name):
    spec = importlib.util.spec_from_file_location(name.replace('-', '_'), Path(__file__).with_name(name + '.py'))
    module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module); return module


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--kernel', type=Path, required=True); p.add_argument('--initramfs', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True); p.add_argument('--timeout', type=int, default=180)
    p.add_argument('--points', nargs='+', choices=POINTS, default=POINTS)
    a = p.parse_args(); cuts, base = load('run-vfat-crashes'), load('run-journal-crashes')
    kernel, initrd, out = a.kernel.resolve(), a.initramfs.resolve(), a.output.resolve()
    assert cuts.digest(kernel) == '4cd2b6b49271f19b20f1a994273acbb709a0c759bf93b52024fd1d239a3d71b8'
    out.mkdir(parents=True, exist_ok=False); results = []

    def command(root_disk, esp, point, recover):
        return base.command(kernel, initrd, root_disk, point, recover) + [
            '-drive', 'if=none,format=raw,cache=writeback,' + ('readonly=on,' if recover else '') + 'file=' + str(esp) + ',id=esp',
            '-device', 'virtio-blk-device,drive=esp,serial=PAD2_PAIRED_ESP_ONLY,logical_block_size=4096,physical_block_size=4096']

    for point in a.points:
        case = out / point; case.mkdir(); original = case / 'preserved-journal-crash.img'; esp = case / 'preserved-esp-crash.img'
        for path, size in [(original, 128), (esp, 512)]:
            with path.open('xb') as f: f.truncate(size * 1024 * 1024)
        cut = cuts.stop_at_marker(command(original, esp, point, False), case / 'cut.log', 'PAD2 PAIRED CUT READY ' + point, a.timeout)
        assert 'PAD2 PAIRED BASELINE VERIFIED' in (case / 'cut.log').read_text(errors='replace')
        before, esp_before = cuts.digest(original), cuts.digest(esp)
        replay = case / 'journal-replay-copy.img'; shutil.copyfile(original, replay)
        reports = []
        for repeat in (1, 2):
            cmd = command(replay, esp, point, True); log = case / f'recovery-{repeat}.log'
            with log.open('wb') as f: result = subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, timeout=a.timeout)
            content = log.read_text(errors='replace')
            if result.returncode or 'PAD2 JOURNAL VM FAIL' in content: raise RuntimeError(content[-9000:])
            marker = 'PAD2_PAIRED_RECOVERY '
            report = json.loads(next(line[len(marker):] for line in content.splitlines() if line.startswith(marker)))
            assert report['status'] == 'PAIRED RECOVERY PASS' and report['point'] == point and not report['cleanup_attempted']
            if repeat == 2:
                assert report['journal'] == reports[0]['guest']['journal'] and report['registry'] == reports[0]['guest']['registry']
            assert cuts.digest(original) == before and cuts.digest(esp) == esp_before
            reports.append({'command': cmd, 'guest': report})
        record = {'point': point, 'status': 'PASS', 'cut': cut, 'preserved_journal_sha256': before, 'esp_sha256_before_and_after': esp_before, 'original_images_unchanged': True, 'recoveries': reports}
        (case / 'result.json').write_text(json.dumps(record, indent=2) + '\n'); results.append(record)
        print(point + ': paired filesystem cut, read-only ESP inspection and repeat reboot PASS', flush=True)
    (out / 'result.json').write_text(json.dumps({'status': 'PAIRED EXT4 VFAT RECOVERY VM PASS', 'kernel_sha256': cuts.digest(kernel), 'initramfs_sha256': cuts.digest(initrd), 'cases': results,
          'scope': __doc__, 'limits': 'Observing fixture and offline marker, no global coordinator/enrollment/owned IPC/write-enablement/physical UFS proof. Dirty ESP is observed, never automatically repaired or retried.'}, indent=2) + '\n')


if __name__ == '__main__': main()

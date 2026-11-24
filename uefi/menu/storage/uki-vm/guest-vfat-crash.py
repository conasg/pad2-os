#!/usr/bin/env python3
"""Observed abrupt VM-stop and read-only recovery; never a tablet utility."""
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import time

POINTS = ('image_flushed', 'published', 'directory_flushed', 'registry-flush-1',
          'registry-flush-2', 'registry-flush-3', 'registry_committed')


def module(name):
    p = Path('/app') / (name + '.py')
    s = importlib.util.spec_from_file_location(name.replace('-', '_'), p)
    m = importlib.util.module_from_spec(s)
    s.loader.exec_module(m)
    return m


def main():
    args = Path('/proc/cmdline').read_text().split()
    point = next(x.split('=', 1)[1] for x in args if x.startswith('pad2.cut='))
    assert point in POINTS
    recovering = 'pad2.vfat.recover=1' in args
    assert os.uname().release == '7.3.0-camerapm'
    assert Path('/proc/device-tree/model').read_bytes().rstrip(b'\0') == b'linux,dummy-virt'
    assert Path('/sys/block/vda/serial').read_text().strip() == 'PAD2_VFAT_ONLY'
    assert Path('/sys/block/vda/size').read_text().strip() == '1048576'
    assert Path('/sys/block/vda/queue/logical_block_size').read_text().strip() == '4096'
    entries, pub = module('managed-entries'), module('publish-uki-offline')
    inputs = json.loads(Path('/app/inputs.json').read_text())
    # Include one real 119 MB image case; smaller fixtures exercise the same
    # remaining commit barriers without needlessly duplicating large payloads.
    selected = inputs['large' if point == 'image_flushed' else 'fixture']
    identity = {'partition': 16, 'start': 100000, 'size': 1000000, 'guid': '13583fae-a3f9-57f3-a971-76d7154ed8f5'}
    initial = entries.encode({'timeout': 5, 'entries': [{'number': 0, 'label': 'Android', 'kind': 'android'},
                                                      {'number': 1, 'label': 'Previous Linux', 'kind': 'linux'}]}, 31)
    root = Path('/esp/CUT')
    target = root / 'EFI/Linux' / ('caihong-' + selected['release'] + '-' + selected['sha256'][:16] + '.efi')

    def inspect():
        return json.loads(subprocess.check_output(['/app/writer', '--inspect', str(root / 'EFI/PAD2/BOOT0.BIN'),
                                                  str(root / 'EFI/PAD2/BOOT1.BIN')], text=True))

    if recovering:
        # The host makes the block device read-only too. No fsck repair, cleanup,
        # retry, mount-rw, journal edit or slot rewrite precedes inspection.
        check = subprocess.run(['/usr/sbin/fsck.fat', '-n', '/dev/vda'], text=True, capture_output=True)
        assert check.returncode in (0, 1), check.stdout + check.stderr
        subprocess.run(['mount', '-t', 'vfat', '-o', 'ro', '/dev/vda', '/esp'], check=True)
        assert (root / 'EFI/PAD2/BOOT0.BIN').read_bytes() == initial
        assert (root / 'EFI/Linux/OLD.BIN').read_bytes() == b'known previous payload fixture'
        state = inspect()
        expected = 32 if point in ('registry-flush-3', 'registry_committed') else 31
        assert state['generation'] == expected and state['timeout'] == 5
        assert state['order'] == ([0, 1, 2] if expected == 32 else [0, 1])
        image_present = target.exists()
        image_hash = hashlib.sha256(target.read_bytes()).hexdigest() if image_present else None
        if point not in ('image_flushed', 'published'):
            assert image_present
        if image_present:
            assert image_hash == selected['sha256']
        # A registered choice may never name an absent or partial image.
        if expected == 32:
            assert image_present and image_hash == selected['sha256']
        temporary = [p.name for p in (root / 'EFI/Linux').glob('.pad2-stage-*')]
        subprocess.run(['umount', '/esp'], check=True)
        report = {'status': 'RECOVERY INVARIANTS PASS', 'point': point, 'registry': state,
                  'old_registry_bytes_unchanged': True, 'old_payload_unchanged': True,
                  'new_image_present': image_present, 'new_image_sha256': image_hash,
                  'expected_image_sha256': selected['sha256'], 'unreferenced_temporaries': temporary,
                  'fsck_returncode': check.returncode, 'fsck_stdout': check.stdout, 'fsck_stderr': check.stderr,
                  'inspection_read_only': True, 'repairs_performed': False,
                  'scope': 'Abrupt VM stop after observed barrier; not a claim of clean filesystem or physical power-loss durability'}
        print('PAD2_VFAT_RECOVERY ' + json.dumps(report, separators=(',', ':')), flush=True)
        print('PAD2 VFAT RECOVERY PASS', flush=True)
        return

    mount = next(line for line in Path('/proc/mounts').read_text().splitlines() if line.split()[1] == '/esp')
    assert mount.split()[0] == '/dev/vda' and mount.split()[2] == 'vfat'
    (root / 'EFI/Linux').mkdir(parents=True)
    (root / 'EFI/PAD2').mkdir()
    (root / '.pad2-offline-esp.json').write_text(json.dumps({'format': 'PAD2-OFFLINE-ESP-1', 'identity': identity}))
    (root / '.pad2-update.lock').touch()
    (root / 'EFI/PAD2/BOOT0.BIN').write_bytes(initial)
    (root / 'EFI/PAD2/BOOT1.BIN').write_bytes(bytes(65536))
    (root / 'EFI/Linux/OLD.BIN').write_bytes(b'known previous payload fixture')
    for p in sorted(root.rglob('*'), reverse=True) + [root, Path('/esp')]:
        fd = os.open(p, os.O_RDONLY | (os.O_DIRECTORY if p.is_dir() else 0))
        try:
            os.fsync(fd)
        finally:
            os.close(fd)
    os.sync()
    assert inspect()['generation'] == 31
    print('PAD2 VFAT BASELINE VERIFIED', flush=True)
    if point.startswith('registry-flush-'):
        os.environ['PAD2_VM_CUT_FLUSH'] = point[-1]

    def checkpoint(event):
        if event == point:
            print('PAD2 VFAT CUT READY ' + point, flush=True)
            while True:
                time.sleep(60)

    pub.publish(root, '/app/' + selected['file'], selected['sha256'], 'caihong', selected['release'],
                'Linux ' + selected['release'], identity, '/app/writer', checkpoint)
    raise AssertionError('Requested stop boundary was not reached')


if __name__ == '__main__':
    try:
        main()
    except subprocess.CalledProcessError as error:
        print('PAD2 VFAT CHILD STDOUT: ' + str(error.stdout), flush=True)
        print('PAD2 VFAT CHILD STDERR: ' + str(error.stderr), flush=True)
        raise

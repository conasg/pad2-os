#!/usr/bin/env python3
"""Runs only inside the guarded networkless VM, after its disposable VFAT mount.

Not a tablet utility. Checks real VFAT operations and real storage exhaustion;
controlled exceptions and clean remounts are not physical power-cut evidence.
"""
import errno
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import subprocess


def module(name):
    p = Path('/app') / (name + '.py')
    s = importlib.util.spec_from_file_location(name.replace('-', '_'), p)
    m = importlib.util.module_from_spec(s)
    s.loader.exec_module(m)
    return m


def main():
    assert os.uname().release == '7.3.0-camerapm'
    assert Path('/proc/device-tree/model').read_bytes().rstrip(b'\0') == b'linux,dummy-virt'
    assert Path('/sys/block/vda/serial').read_text().strip() == 'PAD2_VFAT_ONLY'
    assert Path('/sys/block/vda/queue/logical_block_size').read_text().strip() == '4096'
    mount = next(line for line in Path('/proc/mounts').read_text().splitlines() if line.split()[1] == '/esp')
    assert mount.split()[0] == '/dev/vda' and mount.split()[2] == 'vfat'
    pub, entries = module('publish-uki-offline'), module('managed-entries')
    inputs = json.loads(Path('/app/inputs.json').read_text())
    identity = {'partition': 16, 'start': 100000, 'size': 1000000, 'guid': '13583fae-a3f9-57f3-a971-76d7154ed8f5'}
    initial = entries.encode({'timeout': 5, 'entries': [{'number': 0, 'label': 'Android', 'kind': 'android'},
                                                      {'number': 1, 'label': 'Previous Linux', 'kind': 'linux'}]}, 31)
    roots, results = [], []

    def setup(label):
        root = Path('/esp') / label
        (root / 'EFI/Linux').mkdir(parents=True)
        (root / 'EFI/PAD2').mkdir()
        (root / '.pad2-offline-esp.json').write_text(json.dumps({'format': 'PAD2-OFFLINE-ESP-1', 'identity': identity}))
        (root / '.pad2-update.lock').touch()
        (root / 'EFI/PAD2/BOOT0.BIN').write_bytes(initial)
        (root / 'EFI/PAD2/BOOT1.BIN').write_bytes(bytes(65536))
        (root / 'EFI/Linux/OLD.BIN').write_bytes(b'known previous payload fixture')
        roots.append(root)
        return root

    def inspect(root):
        return json.loads(subprocess.check_output(['/app/writer', '--inspect', str(root / 'EFI/PAD2/BOOT0.BIN'),
                                                  str(root / 'EFI/PAD2/BOOT1.BIN')], text=True))

    def publish(root, callback=lambda name: None, large=False):
        item = inputs['large' if large else 'fixture']
        return pub.publish(root, '/app/' + item['file'], item['sha256'], 'caihong', item['release'],
                           'Linux ' + item['release'], identity, '/app/writer', callback)

    def old_survives(root, generation):
        assert (root / 'EFI/PAD2/BOOT0.BIN').read_bytes() == initial
        assert (root / 'EFI/Linux/OLD.BIN').read_bytes() == b'known previous payload fixture'
        assert not list((root / 'EFI/Linux').glob('.pad2-stage-*'))
        record = inspect(root)
        assert record['generation'] == generation and record['order'][:2] == [0, 1] and record['timeout'] == 5

    def passed(name, **extra):
        results.append({'case': name, 'status': 'PASS', **extra})
        print('PAD2 VFAT CASE PASS: ' + name, flush=True)

    root = setup('normal')
    first = publish(root)
    assert first['registry']['generation'] == 32 and first['registry']['order'] == [0, 1, 2]
    old_survives(root, 32)
    passed('rename-no-replace, flush, readback and C registry append')
    repeated = publish(root)
    assert repeated['registry']['already_present'] and repeated['registry']['generation'] == 32
    old_survives(root, 32)
    passed('idempotent retry on VFAT')

    for point in ('copy_chunk', 'published', 'registry_committed'):
        root = setup('interrupt-' + point)

        def stop(event, point=point):
            if event == point:
                raise OSError(errno.EIO, 'controlled interruption')

        try:
            publish(root, stop)
        except OSError:
            pass
        else:
            raise AssertionError('Interruption not reached')
        old_survives(root, 32 if point == 'registry_committed' else 31)
        result = publish(root)
        assert result['registry']['generation'] == 32
        old_survives(root, 32)
        passed('controlled interruption and retry at ' + point)

    root = setup('racing-destination')
    collision = []

    def race(event):
        if event == 'before_publish':
            item = inputs['fixture']
            name = 'caihong-' + item['release'] + '-' + item['sha256'][:16] + '.efi'
            path = root / 'EFI/Linux' / name
            path.write_bytes(b'preserve racing file')
            collision.append(path)

    try:
        publish(root, race)
    except FileExistsError:
        pass
    else:
        raise AssertionError('VFAT rename overwrote destination')
    assert collision[0].read_bytes() == b'preserve racing file'
    old_survives(root, 31)
    passed('actual VFAT no-replace collision')

    root = setup('casefold-conflict')
    item = inputs['fixture']
    name = ('caihong-' + item['release'] + '-' + item['sha256'][:16] + '.efi').upper()
    target = root / 'EFI/Linux' / name
    target.write_bytes(b'different case-insensitive destination')
    try:
        publish(root)
    except ValueError:
        pass
    else:
        raise AssertionError('Ignored VFAT case-folded immutable conflict')
    assert target.read_bytes() == b'different case-insensitive destination'
    old_survives(root, 31)
    passed('case-insensitive immutable conflict')

    root = setup('real-enospc')
    filled = False

    def fill(event):
        nonlocal filled
        if event != 'stage_created':
            return
        fd = os.open('/esp/FILL.BIN', os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        total = 0
        try:
            block = bytes(1024 * 1024)
            while True:
                try:
                    n = os.write(fd, block)
                except OSError as error:
                    assert error.errno == errno.ENOSPC
                    filled = True
                    break
                total += n
            os.fsync(fd)
        finally:
            os.close(fd)
        print('PAD2 VFAT DISK FILLED: ' + str(total), flush=True)

    try:
        publish(root, fill)
    except OSError as error:
        assert error.errno == errno.ENOSPC and filled
    else:
        raise AssertionError('Full VFAT did not refuse publication')
    old_survives(root, 31)
    os.unlink('/esp/FILL.BIN')
    os.sync()
    result = publish(root)
    assert result['registry']['generation'] == 32
    old_survives(root, 32)
    passed('real VFAT ENOSPC after preflight, cleanup and retry')

    root = setup('large-linux')
    result = publish(root, large=True)
    assert result['registry']['generation'] == 32
    old_survives(root, 32)
    assert publish(root, large=True)['registry']['already_present']
    passed('real Linux UKI publication and retry', bytes=inputs['large']['bytes'], sha256=inputs['large']['sha256'])

    os.sync()
    subprocess.run(['umount', '/esp'], check=True)
    check = subprocess.run(['/usr/sbin/fsck.fat', '-n', '/dev/vda'], text=True, capture_output=True)
    print(check.stdout + check.stderr, flush=True)
    assert check.returncode == 0
    subprocess.run(['mount', '-t', 'vfat', '-o', 'rw,flush', '/dev/vda', '/esp'], check=True)
    for root in roots:
        old_survives(root, 31 if root.name in ('racing-destination', 'casefold-conflict') else 32)
    passed('clean unmount, filesystem check and remount preserve registry choices')

    subprocess.run(['mount', '-o', 'remount,ro', '/esp'], check=True)
    root = Path('/esp/normal')
    try:
        publish(root)
    except OSError as error:
        assert error.errno == errno.EROFS
    else:
        raise AssertionError('Read-only filesystem accepted update lock/append')
    old_survives(root, 32)
    passed('read-only VFAT refuses publication and retains default')
    subprocess.run(['umount', '/esp'], check=True)
    report = {'status': 'PASS', 'kernel': list(os.uname()), 'sector_bytes': 4096, 'filesystem': 'vfat/FAT32',
              'cases': results, 'scope': __doc__,
              'limits': 'Virtual block device and clean remount; not physical power cuts, UFS durability, live mount adapter, tablet execution or module deployment'}
    print('PAD2_VFAT_RESULT ' + json.dumps(report, separators=(',', ':')), flush=True)
    print('PAD2 VFAT VM SUITE PASS', flush=True)


if __name__ == '__main__':
    try:
        main()
    except subprocess.CalledProcessError as error:
        print('PAD2 VFAT CHILD STDOUT: ' + str(error.stdout), flush=True)
        print('PAD2 VFAT CHILD STDERR: ' + str(error.stderr), flush=True)
        raise

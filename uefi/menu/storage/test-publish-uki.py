#!/usr/bin/env python3
"""Linux filesystem fault tests of real image publication and C registry append.

Uses a valid VM fixture UKI or an explicit offline image. Ordinary container
filesystem only: no mounted ESP, physical media, or claimed power-cut proof.
"""
import argparse
import errno
import fcntl
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
from types import SimpleNamespace
from unittest.mock import patch


def module(path):
    spec = importlib.util.spec_from_file_location(path.stem.replace('-', '_'), path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--image', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--release', default='vm-protocol-fixture')
    a = p.parse_args()
    out = a.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    here = Path(__file__).resolve().parent
    pub, entries = module(here / 'publish-uki-offline.py'), module(here / 'managed-entries.py')
    writer = out / 'writer'
    subprocess.run(['clang', '-fsanitize=address,undefined', '-g', str(here / 'boot-store-tool.c'), '-o', str(writer)], check=True)
    identity = {'partition': 16, 'start': 100000, 'size': 1000000, 'guid': '13583fae-a3f9-57f3-a971-76d7154ed8f5'}
    initial = entries.encode({'timeout': 5, 'entries': [{'number': 0, 'label': 'Android', 'kind': 'android'},
                                                      {'number': 1, 'label': 'Old Linux', 'kind': 'linux'}]}, 9)
    image = out / 'approved.efi'
    shutil.copyfile(a.image, image)
    sha = hashlib.sha256(image.read_bytes()).hexdigest()
    name = 'caihong-' + a.release + '-' + sha[:16] + '.efi'
    results = []

    def setup(label):
        root = out / label
        (root / 'EFI/Linux').mkdir(parents=True)
        (root / 'EFI/PAD2').mkdir()
        (root / '.pad2-offline-esp.json').write_text(json.dumps({'format': 'PAD2-OFFLINE-ESP-1', 'identity': identity}))
        (root / '.pad2-update.lock').touch()
        (root / 'EFI/PAD2/BOOT0.BIN').write_bytes(initial)
        (root / 'EFI/PAD2/BOOT1.BIN').write_bytes(bytes(65536))
        (root / 'EFI/Linux/accepted-old.efi').write_bytes(b'old payload must survive unchanged')
        return root

    def inspect(root):
        return json.loads(subprocess.check_output([str(writer), '--inspect', str(root / 'EFI/PAD2/BOOT0.BIN'),
                                                  str(root / 'EFI/PAD2/BOOT1.BIN')], text=True))

    def execute(root, callback=lambda name: None):
        return pub.publish(root, image, sha, 'caihong', a.release, 'Linux new test', identity, writer, callback)

    def unchanged(root):
        assert (root / 'EFI/PAD2/BOOT0.BIN').read_bytes() == initial
        assert (root / 'EFI/Linux/accepted-old.efi').read_bytes() == b'old payload must survive unchanged'
        assert not list((root / 'EFI/Linux').glob('.pad2-stage-*'))

    root = setup('success')
    events = []
    r = execute(root, events.append)
    assert r['registry']['order'] == [0, 1, 2] and r['registry']['generation'] == 10
    assert hashlib.sha256((root / 'EFI/Linux' / name).read_bytes()).hexdigest() == sha
    assert events.index('directory_flushed') < events.index('before_registry') < events.index('registry_committed')
    unchanged(root)
    retry = execute(root)
    assert retry['registry']['generation'] == 10 and retry['registry']['already_present']
    results.append('normal publish and idempotent repeat; default and prior image preserved')

    for point in ('validated', 'stage_created', 'copy_chunk', 'image_flushed', 'image_verified', 'before_publish',
                  'published', 'directory_flushed', 'before_registry', 'registry_committed'):
        root = setup('interrupt-' + point)

        def interrupt(event, point=point):
            if event == point:
                raise OSError(errno.EIO, 'injected interruption at ' + point)

        try:
            execute(root, interrupt)
        except OSError:
            pass
        else:
            raise AssertionError('Fault was not reached: ' + point)
        unchanged(root)
        state = inspect(root)
        assert state['generation'] == (10 if point == 'registry_committed' else 9)
        assert state['order'][:2] == [0, 1]
        # Published orphans are safe to reuse; never delete after an ambiguous commit.
        again = execute(root)
        assert again['registry']['generation'] == 10 and again['registry']['order'] == [0, 1, 2]
        assert hashlib.sha256((root / 'EFI/Linux' / name).read_bytes()).hexdigest() == sha
        results.append('interruption/retry at ' + point)

    for mode in ('short-write', 'enospc-after-partial-write', 'stage-fsync-error', 'published-fsync-error', 'directory-fsync-error'):
        root = setup(mode)
        real_write, real_sync = os.write, os.fsync
        calls = [0]

        def write(fd, block):
            calls[0] += 1
            if calls[0] == 1:
                return real_write(fd, block[:17])
            if mode == 'enospc-after-partial-write':
                raise OSError(errno.ENOSPC, 'injected full filesystem')
            return real_write(fd, block)

        def sync(fd):
            calls[0] += 1
            fail = {'stage-fsync-error': 1, 'published-fsync-error': 2, 'directory-fsync-error': 3}[mode]
            if calls[0] == fail:
                raise OSError(errno.EIO, 'injected fsync failure')
            return real_sync(fd)

        target, replacement = ('write', write) if mode in ('short-write', 'enospc-after-partial-write') else ('fsync', sync)
        with patch.object(pub.os, target, replacement):
            try:
                execute(root)
            except OSError:
                assert mode != 'short-write'
            else:
                assert mode == 'short-write'
        unchanged(root)
        assert inspect(root)['generation'] == (10 if mode == 'short-write' else 9)
        results.append(mode)

    root = setup('concurrent-lock')
    with (root / '.pad2-update.lock').open('rb') as f:
        fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
        try:
            execute(root)
        except BlockingIOError:
            pass
        else:
            raise AssertionError('Accepted concurrent writer')
    unchanged(root)
    assert inspect(root)['generation'] == 9
    results.append('second publisher refused while update lock held')

    root = setup('immutable-conflict')
    (root / 'EFI/Linux' / name).write_bytes(b'conflicting immutable file')
    try:
        execute(root)
    except ValueError:
        pass
    else:
        raise AssertionError('Overwrote immutable target')
    assert (root / 'EFI/Linux' / name).read_bytes() == b'conflicting immutable file'
    unchanged(root)
    assert inspect(root)['generation'] == 9
    results.append('existing different target refused without overwrite')

    root = setup('publish-race')

    def race(event):
        if event == 'before_publish':
            (root / 'EFI/Linux' / name).write_bytes(b'racing destination')

    try:
        execute(root, race)
    except FileExistsError:
        pass
    else:
        raise AssertionError('rename replaced racing destination')
    assert (root / 'EFI/Linux' / name).read_bytes() == b'racing destination'
    unchanged(root)
    assert inspect(root)['generation'] == 9
    results.append('rename no-replace preserves racing destination')

    root = setup('post-publish-corruption')

    def corrupt(event):
        if event == 'before_registry':
            with (root / 'EFI/Linux' / name).open('r+b') as f:
                f.write(b'BAD')

    try:
        execute(root, corrupt)
    except ValueError:
        pass
    else:
        raise AssertionError('Registered corrupt published image')
    unchanged(root)
    assert inspect(root)['generation'] == 9
    results.append('published-file change detected before registry append')
    root = setup('space-reserve')
    with patch.object(pub.os, 'fstatvfs', lambda fd: SimpleNamespace(f_flag=0, f_frsize=4096, f_bavail=1)):
        try:
            execute(root)
        except OSError as error:
            assert error.errno == errno.ENOSPC
        else:
            raise AssertionError('Ignored staging headroom')
    unchanged(root)
    assert inspect(root)['generation'] == 9 and not (root / 'EFI/Linux' / name).exists()
    results.append('insufficient reserve refused before creating stage')
    root = setup('identity-mismatch')
    (root / '.pad2-offline-esp.json').write_text('{}')
    try:
        execute(root)
    except ValueError:
        pass
    else:
        raise AssertionError('Ignored sandbox identity')
    unchanged(root)
    assert inspect(root)['generation'] == 9
    results.append('wrong sandbox identity refused without publication')
    root = setup('directory-symlink')
    (root / 'EFI/Linux').rename(root / 'outside')
    (root / 'EFI/Linux').symlink_to(root / 'outside')
    try:
        execute(root)
    except OSError:
        pass
    else:
        raise AssertionError('Followed destination-directory symlink')
    unchanged(root)
    assert inspect(root)['generation'] == 9 and not (root / 'outside' / name).exists()
    results.append('destination directory symlink refused')
    root = setup('full-registry')
    full = {'entries': [{'number': 0, 'label': 'Android', 'kind': 'android'}] +
                       [{'number': n, 'label': 'Other ' + str(n), 'kind': 'efi', **identity,
                         'path': '\\EFI\\Linux\\other-' + str(n) + '.efi'} for n in range(1, 32)]}
    full_bytes = entries.encode(full, 9)
    (root / 'EFI/PAD2/BOOT0.BIN').write_bytes(full_bytes)
    try:
        execute(root)
    except subprocess.CalledProcessError:
        pass
    else:
        raise AssertionError('Pruned a full registry')
    assert (root / 'EFI/PAD2/BOOT0.BIN').read_bytes() == full_bytes and not any((root / 'EFI/PAD2/BOOT1.BIN').read_bytes())
    assert hashlib.sha256((root / 'EFI/Linux' / name).read_bytes()).hexdigest() == sha
    assert len(inspect(root)['order']) == 32
    results.append('full registry leaves a complete unreferenced image and all old choices')
    root = setup('bad-architecture')
    bad = out / 'bad-architecture.efi'
    content = bytearray(image.read_bytes())
    pe = int.from_bytes(content[60:64], 'little')
    content[pe+4:pe+6] = b'\x64\x86'
    bad.write_bytes(content)
    try:
        pub.publish(root, bad, hashlib.sha256(content).hexdigest(), 'caihong', a.release, 'Wrong arch', identity, writer)
    except ValueError:
        pass
    else:
        raise AssertionError('Published wrong architecture')
    unchanged(root)
    assert inspect(root)['generation'] == 9
    results.append('image architecture checked before any publication')
    root = setup('release-mismatch')
    try:
        pub.publish(root, image, sha, 'caihong', 'incorrect-release', 'Wrong release', identity, writer)
    except ValueError:
        pass
    else:
        raise AssertionError('Accepted filename/release different from embedded uname')
    unchanged(root)
    assert inspect(root)['generation'] == 9
    results.append('embedded release must match the version being published')
    (out / 'result.json').write_text(json.dumps({'status': 'PASS', 'cases': results, 'image_sha256': sha,
        'scope': __doc__, 'limits': 'Controlled exceptions/syscall faults on ordinary Linux filesystem; not physical power cuts, FAT qualification, a live ESP adapter, or package integration'}, indent=2) + '\n')
    print('PASS: ' + str(len(results)) + ' Linux publication/fault scenarios', flush=True)


if __name__ == '__main__':
    main()

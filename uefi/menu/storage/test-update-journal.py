#!/usr/bin/env python3
"""Root-only Linux temporary-filesystem fault tests, not power-cut proof."""
import argparse
import errno
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import shutil
import stat
from unittest.mock import patch


def load(path):
    spec = importlib.util.spec_from_file_location(path.stem.replace('-', '_'), path)
    module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module); return module


def main():
    parser = argparse.ArgumentParser(description=__doc__); parser.add_argument('--output', type=Path, required=True); args = parser.parse_args()
    out = args.output.resolve(); assert str(out).startswith('/tmp/') and os.geteuid() == 0
    out.mkdir(mode=0o700, exist_ok=False); out.chmod(0o700)
    module = load(Path(__file__).with_name('update-journal.py')); device = out.stat().st_dev; forbidden = device + 1; transaction = '1234567890abcdef' * 2
    results = []

    def passed(name):
        results.append(name); print('PAD2 JOURNAL CASE ' + name, flush=True)

    def setup(name):
        root = out / name; root.mkdir(mode=0o700); root.chmod(0o700)
        journal = module.Journal(root, transaction, device, forbidden, create=True)
        first = journal.append('intent', {'image_sha256': '1' * 64, 'scope': 'test data only'}, 0, module.ZERO)
        return root, journal, first['record']['checksum']

    def reopen(root):
        return module.Journal(root, transaction, device, forbidden)

    def refused(call):
        try:
            call()
        except (OSError, ValueError, TypeError, RecursionError):
            return
        raise AssertionError('Operation unexpectedly accepted')

    root, journal, tail = setup('normal'); old = (root / 'record-00000000.json').read_bytes()
    answer = journal.append('stage_create_intent', {'stage': 'owned basename data'}, 1, tail)
    view = journal.inspect(); assert len(view['records']) == 2 and not view['pending'] and not view['write_authorized'] and answer['durable'] and not answer['already_recorded']
    assert stat.S_IMODE((root / 'record-00000001.json').stat().st_mode) == 0o400
    count = len(os.listdir('/proc/self/fd')); refused(lambda: reopen(root)); assert len(os.listdir('/proc/self/fd')) == count
    journal.close(); passed('immutable chain, explicit CAS, root profile and competing writer refusal')

    for point in ['created', 'written', 'file_flushed', 'before_install', 'installed', 'directory_flushed']:
        root, journal, tail = setup('fault-' + point)
        def fail(event, point=point):
            if event == point: raise OSError(errno.EIO, 'controlled ' + point)
        refused(lambda: journal.append('stage_create_intent', {'stage': point}, 1, tail, checkpoint=fail)); refused(journal.inspect); journal.close()
        with reopen(root) as recovered:
            view = recovered.inspect()
            if point in ['installed', 'directory_flushed']:
                assert len(view['records']) == 2 and not view['pending']
                answer = recovered.append('stage_create_intent', {'stage': point}, 1, tail); assert answer['already_recorded'] and answer['durable']
            else:
                assert len(view['records']) == 1 and len(view['pending']) == 1
                recovered.discard_pending(view['snapshot']); assert not recovered.inspect()['pending']
                recovered.append('stage_create_intent', {'stage': point}, 1, tail)
            assert (root / 'record-00000000.json').read_bytes() == old
        passed('interruption and observed recovery at ' + point)

    for number, name in [(1, 'file-fsync'), (2, 'directory-fsync')]:
        root, journal, tail = setup(name); real = module.os.fsync; calls = [0]
        def fail(fd):
            calls[0] += 1
            if calls[0] == number: raise OSError(errno.EIO, 'controlled fsync')
            return real(fd)
        with patch.object(module.os, 'fsync', fail): refused(lambda: journal.append('checkpoint', {'x': 1}, 1, tail))
        journal.close()
        with reopen(root) as recovered:
            view = recovered.inspect()
            if view['pending']: recovered.discard_pending(view['snapshot'])
            answer = recovered.append('checkpoint', {'x': 1}, 1, tail); assert answer['durable']
        passed(name + ' error is not acknowledged and requires fresh inspection')

    root, journal, tail = setup('short-write'); real = module.os.write
    with patch.object(module.os, 'write', lambda fd, block: real(fd, block[:7])): journal.append('checkpoint', {'x': 1}, 1, tail)
    journal.close(); passed('short writes complete exact bounded record')
    root, journal, tail = setup('zero-write')
    with patch.object(module.os, 'write', lambda *_: 0): refused(lambda: journal.append('checkpoint', {}, 1, tail))
    journal.close()
    with reopen(root) as recovered:
        view = recovered.inspect(); assert len(view['records']) == 1 and len(view['pending']) == 1; recovered.discard_pending(view['snapshot'])
    passed('zero write leaves unpublished pending record and no acknowledgement')

    root, journal, tail = setup('cas'); journal.append('checkpoint', {}, 1, tail); refused(lambda: journal.append('intent', {'image_sha256': '1' * 64, 'scope': 'test data only'}, 0, module.ZERO)); journal.close()
    with reopen(root) as recovered: assert len(recovered.inspect()['records']) == 2
    passed('non-tail replay cannot duplicate or rewind record sequence')
    root, journal, tail = setup('wrong-prev'); refused(lambda: journal.append('checkpoint', {}, 1, '2' * 64)); journal.close(); assert len(list(root.glob('record-*'))) == 1
    passed('wrong previous digest refuses without creating another record')

    root, journal, tail = setup('mutation'); details = {'x': 1}
    journal.append('checkpoint', details, 1, tail, checkpoint=lambda name: details.update(x=2) if name == 'created' else None)
    assert journal.inspect()['records'][-1]['details'] == {'x': 1}; journal.close(); passed('caller data mutation cannot change encoded or returned record')

    root, journal, tail = setup('replacement-race'); real = module.no_replace
    def race(directory, source, destination):
        (root / destination).write_bytes(b'foreign record sentinel'); (root / destination).chmod(0o400); return real(directory, source, destination)
    with patch.object(module, 'no_replace', race): refused(lambda: journal.append('checkpoint', {}, 1, tail))
    journal.close(); assert (root / 'record-00000001.json').read_bytes() == b'foreign record sentinel'; refused(lambda: reopen(root)); passed('no-replace installation preserves colliding record and refuses corruption')

    for name in ['checksum', 'noncanonical', 'duplicate-key', 'truncated', 'chain', 'hole']:
        root, journal, tail = setup('corrupt-' + name); journal.append('checkpoint', {}, 1, tail); journal.close()
        target = root / 'record-00000001.json'; value = json.loads(target.read_bytes())
        if name == 'checksum': value['checksum'] = module.ZERO; raw = module.canonical(value) + b'\n'
        elif name == 'noncanonical': raw = json.dumps(value, indent=2).encode() + b'\n'
        elif name == 'duplicate-key': raw = b'{"format":"x",' + target.read_bytes()[1:]
        elif name == 'truncated': raw = target.read_bytes()[:11]
        elif name == 'chain':
            value['previous'] = '9' * 64; value['checksum'] = hashlib.sha256(module.canonical({k:v for k,v in value.items() if k != 'checksum'})).hexdigest(); raw = module.canonical(value) + b'\n'
        else:
            (root / 'record-00000000.json').unlink(); raw = target.read_bytes()
        target.chmod(0o600); target.write_bytes(raw); target.chmod(0o400); refused(lambda: reopen(root)); assert target.read_bytes() == raw; passed('corrupt journal refused without repair: ' + name)

    for name in ['symlink', 'hardlink']:
        root, journal, tail = setup(name); journal.close(); target = root / 'record-00000000.json'; other = out / ('outside-' + name)
        if name == 'symlink': other.write_bytes(b'outside sentinel'); target.unlink(); target.symlink_to(other)
        else: os.link(target, other)
        refused(lambda: reopen(root)); assert other.read_bytes() == (b'outside sentinel' if name == 'symlink' else old); passed(name + ' journal record refused')

    for name in ['directory-mode', 'directory-owner', 'lock-replaced', 'directory-replaced']:
        root, journal, tail = setup(name)
        if name == 'directory-mode': root.chmod(0o777)
        elif name == 'directory-owner': os.chown(root, 1, 0)
        elif name == 'lock-replaced': (root / '.lock').rename(root / 'old-lock'); (root / '.lock').touch(mode=0o600)
        else: root.rename(root.with_name(root.name + '-moved')); root.mkdir(mode=0o700)
        refused(lambda: journal.append('checkpoint', {}, 1, tail)); journal.close(); passed('held binding change refused: ' + name)

    for name, expected, forbidden_value in [('same-device', device, device), ('wrong-device', device + 10, forbidden)]:
        root = out / name; root.mkdir(mode=0o700); root.chmod(0o700); refused(lambda: module.Journal(root, transaction, expected, forbidden_value, create=True)); assert not list(root.iterdir()); passed(name + ' refuses before journal creation')
    root, journal, tail = setup('foreign-transaction'); journal.close(); refused(lambda: module.Journal(root, 'a' * 32, device, forbidden)); passed('transaction identity does not follow arbitrary record contents')

    for name, details in [('float', {'x': 1.5}), ('oversize', {'x': 'a' * 1025}), ('depth', {'x': [[[[[[[[[1]]]]]]]]]}), ('nul', {'x': '\0'})]:
        root, journal, tail = setup('bad-' + name); refused(lambda: journal.append('checkpoint', details, 1, tail)); journal.close(); assert len(list(root.glob('record-*'))) == 1; passed('bounded data refusal: ' + name)

    root, journal, tail = setup('capacity')
    for sequence in range(1, module.MAX_RECORDS): tail = journal.append('checkpoint', {'n': sequence}, sequence, tail)['record']['checksum']
    refused(lambda: journal.append('checkpoint', {}, module.MAX_RECORDS, tail)); journal.close(); assert len(list(root.glob('record-*'))) == module.MAX_RECORDS; passed('bounded capacity refuses without rotation or old-record deletion')
    root, journal, tail = setup('pending-snapshot'); refused(lambda: journal.append('checkpoint', {}, 1, tail, checkpoint=lambda _: (_ for _ in ()).throw(OSError(errno.EIO, 'stop')))); journal.close()
    with reopen(root) as recovered:
        view = recovered.inspect(); assert view['pending']; refused(lambda: recovered.discard_pending('0' * 64))
    assert list(root.glob('.pending-*')); passed('pending discard requires exact freshly observed snapshot')

    root, journal, tail = setup('forked-worker'); child = os.fork()
    if child == 0:
        try:
            journal.append('checkpoint', {}, 1, tail)
        except module.JournalError:
            journal.close(); os._exit(0)
        os._exit(1)
    _, status = os.waitpid(child, 0); assert os.WIFEXITED(status) and os.WEXITSTATUS(status) == 0
    assert len(journal.inspect()['records']) == 1
    journal.append('checkpoint', {}, 1, tail); journal.close(); passed('forked copy cannot reuse journal owner; parent session remains valid')

    (out / 'result.json').write_text(json.dumps({'status': 'PASS', 'cases': results, 'count': len(results),
        'scope': 'Root-only ordinary Linux filesystem tests with controlled I/O faults; no persistent-media power cuts, ESP access or write authorization'}, indent=2) + '\n')
    print('PAD2 JOURNAL TESTS PASS ' + str(len(results)), flush=True)


if __name__ == '__main__': main()

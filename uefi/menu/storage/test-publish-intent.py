#!/usr/bin/env python3
"""Offline publisher + journal protocol on separate temporary filesystems.

    Journal is on container tmpfs: fsync/ordering tests, NOT power-cut proof.
    Publisher retains its offline marker; no actual ESP/device activation.
"""
import argparse
import errno
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
from unittest.mock import patch


def load(path):
    spec = importlib.util.spec_from_file_location(path.stem.replace('-', '_'), path)
    module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module); return module


def main():
    parser = argparse.ArgumentParser(description=__doc__); parser.add_argument('--image', type=Path, required=True); parser.add_argument('--output', type=Path, required=True); parser.add_argument('--release', default='vm-protocol-fixture'); args = parser.parse_args()
    out = args.output.resolve(); assert str(out).startswith('/tmp/') and os.geteuid() == 0
    out.mkdir(exist_ok=False); journal_root = Path('/dev/shm') / (out.name + '-journals'); journal_root.mkdir(mode=0o700, exist_ok=False); journal_root.chmod(0o700)
    assert journal_root.stat().st_dev != out.stat().st_dev
    here = Path(__file__).resolve().parent
    pub, protocol, jm, entries = [load(here / (name + '.py')) for name in ['publish-uki-offline', 'publish-intent', 'update-journal', 'managed-entries']]
    writer = out / 'writer'; subprocess.run(['clang', '-fsanitize=address,undefined', '-g', str(here / 'boot-store-tool.c'), '-o', str(writer)], check=True)
    image = out / 'approved.efi'; shutil.copyfile(args.image, image); sha = hashlib.sha256(image.read_bytes()).hexdigest()
    identity = {'partition': 16, 'start': 100000, 'size': 1000000, 'guid': '13583fae-a3f9-57f3-a971-76d7154ed8f5'}
    initial = entries.encode({'timeout': 5, 'entries': [{'number': 0, 'label': 'Android', 'kind': 'android'}, {'number': 1, 'label': 'Old Linux', 'kind': 'linux'}]}, 9)
    results = []

    def passed(name): results.append(name); print('PAD2 PUBLISH INTENT CASE ' + name, flush=True)

    def setup(label):
        root = out / label; (root / 'EFI/Linux').mkdir(parents=True); (root / 'EFI/PAD2').mkdir()
        (root / '.pad2-offline-esp.json').write_text(json.dumps({'format': 'PAD2-OFFLINE-ESP-1', 'identity': identity})); (root / '.pad2-update.lock').touch()
        (root / 'EFI/PAD2/BOOT0.BIN').write_bytes(initial); (root / 'EFI/PAD2/BOOT1.BIN').write_bytes(bytes(65536)); (root / 'EFI/Linux/accepted-old.efi').write_bytes(b'accepted sentinel')
        transaction = hashlib.sha256(label.encode()).hexdigest()[:32]; path = journal_root / label; path.mkdir(mode=0o700); path.chmod(0o700)
        journal = jm.Journal(path, transaction, journal_root.stat().st_dev, root.stat().st_dev, create=True)
        first = journal.append('intent', {'image_sha256': sha, 'scope': 'offline test only'}, 0, jm.ZERO)
        return root, journal, transaction, first['record']['checksum']

    def execute(root, transaction, intent, checkpoint=lambda _: None):
        return pub.publish(root, image, sha, 'caihong', args.release, 'Intent test', identity, writer, checkpoint, intent=intent, transaction=transaction)

    def inspect(root):
        return json.loads(subprocess.check_output([str(writer), '--inspect', str(root / 'EFI/PAD2/BOOT0.BIN'), str(root / 'EFI/PAD2/BOOT1.BIN')], text=True))

    def before_mutation(root):
        assert (root / 'EFI/PAD2/BOOT0.BIN').read_bytes() == initial and inspect(root)['generation'] == 9
        assert (root / 'EFI/Linux/accepted-old.efi').read_bytes() == b'accepted sentinel'
        assert not list((root / 'EFI/Linux').glob('.pad2-stage-*')) and not list((root / 'EFI/Linux').glob('caihong-*.efi'))

    def acknowledge(root, journal, tail, payload):
        assert not (root / 'EFI/Linux' / payload['stage']).exists()
        assert payload['image_sha256'] == sha and payload['image_bytes'] == image.stat().st_size and payload['identity'] == identity
        result = journal.append('stage_create_intent', payload, 1, tail)
        assert not (root / 'EFI/Linux' / payload['stage']).exists()
        return protocol.acknowledge(payload, result)

    root, journal, transaction, tail = setup('success'); seen = []
    def good(payload): seen.append(json.loads(json.dumps(payload))); return acknowledge(root, journal, tail, payload)
    result = execute(root, transaction, good); assert len(seen) == 1 and result['registry']['generation'] == 10 and inspect(root)['order'] == [0, 1, 2]
    assert journal.inspect()['records'][1]['details'] == seen[0]
    assert hashlib.sha256((root / 'EFI/Linux' / seen[0]['target']).read_bytes()).hexdigest() == sha
    assert not list((root / 'EFI/Linux').glob('.pad2-stage-*')) and (root / 'EFI/Linux/accepted-old.efi').read_bytes() == b'accepted sentinel'
    execute(root, transaction, lambda _: (_ for _ in ()).throw(AssertionError('Existing immutable destination must not create a new stage')))
    assert inspect(root)['generation'] == 10 and len(journal.inspect()['records']) == 2; journal.close(); passed('durable matching intent precedes creation; publication and idempotent existing-image path preserved')

    for mode in ['none', 'boolean', 'wrong-transaction', 'wrong-intent', 'bad-record-hash', 'boolean-sequence', 'oversize-sequence', 'not-durable', 'extra-key']:
        root, journal, transaction, tail = setup('bad-ack-' + mode)
        def bad(payload, mode=mode):
            ack = acknowledge(root, journal, tail, payload)
            if mode == 'none': return None
            if mode == 'boolean': return True
            if mode == 'wrong-transaction': ack['transaction'] = '0' * 32
            if mode == 'wrong-intent': ack['intent_sha256'] = '0' * 64
            if mode == 'bad-record-hash': ack['journal_record_sha256'] = 'invalid'
            if mode == 'boolean-sequence': ack['journal_sequence'] = True
            if mode == 'oversize-sequence': ack['journal_sequence'] = 64
            if mode == 'not-durable': ack['durable'] = False
            if mode == 'extra-key': ack['permission'] = True
            return ack
        try: execute(root, transaction, bad)
        except ValueError: pass
        else: raise AssertionError('Bad acknowledgement accepted: ' + mode)
        before_mutation(root); journal.close(); passed('pre-create acknowledgement refusal: ' + mode)

    for mode in ['before-record', 'lost-ack']:
        root, journal, transaction, tail = setup(mode); seen = []
        def stop(payload):
            seen.append(json.loads(json.dumps(payload)))
            if mode == 'lost-ack': acknowledge(root, journal, tail, payload)
            raise OSError(errno.EIO, 'controlled missing acknowledgement')
        try: execute(root, transaction, stop)
        except OSError as error: assert error.errno == errno.EIO
        else: raise AssertionError('Checkpoint did not stop')
        before_mutation(root); path = journal.directory; journal.close()
        with jm.Journal(path, transaction, journal_root.stat().st_dev, root.stat().st_dev) as recovered:
            view = recovered.inspect(); assert len(view['records']) == (2 if mode == 'lost-ack' else 1)
            if mode == 'lost-ack':
                replay = recovered.append('stage_create_intent', seen[0], 1, tail); assert replay['already_recorded']; ack = protocol.acknowledge(seen[0], replay)
                other = dict(seen[0], stage='.pad2-stage-' + transaction + '-' + 'f' * 24 + '.tmp')
                try: protocol.validate_ack(other, ack)
                except ValueError: pass
                else: raise AssertionError('Old ack authorized a new stage name')
        passed(mode + ' preserves no-creation state; observed tail can be reconciled without authorizing another basename')

    root, journal, transaction, tail = setup('mutated-request')
    def mutate(payload):
        ack = acknowledge(root, journal, tail, payload); payload['stage'] = '../foreign'; return ack
    try: execute(root, transaction, mutate)
    except ValueError: pass
    else: raise AssertionError('Mutated request accepted')
    before_mutation(root); assert journal.inspect()['records'][1]['details']['stage'].startswith('.pad2-stage-' + transaction); journal.close(); passed('observer mutation cannot redirect paths or change the recorded request')

    root, journal, transaction, tail = setup('create-collision'); foreign = []
    def collide(payload):
        ack = acknowledge(root, journal, tail, payload); path = root / 'EFI/Linux' / payload['stage']; path.write_bytes(b'foreign collision'); foreign.append(path); return ack
    try: execute(root, transaction, collide)
    except FileExistsError: pass
    else: raise AssertionError('Exclusive creation overwrote a stage')
    assert foreign[0].read_bytes() == b'foreign collision' and inspect(root)['generation'] == 9; journal.close(); passed('failed exclusive creation never removes the colliding foreign file')

    root, journal, transaction, tail = setup('replaced-stage'); owned = []
    def intent(payload): owned.append(payload['stage']); return acknowledge(root, journal, tail, payload)
    def replace(event):
        if event == 'before_publish':
            path = root / 'EFI/Linux' / owned[0]; path.rename(path.with_name('moved-original')); path.write_bytes(b'foreign replacement')
    try: execute(root, transaction, intent, replace)
    except ValueError: pass
    else: raise AssertionError('Replaced stage published')
    assert (root / 'EFI/Linux' / owned[0]).read_bytes() == b'foreign replacement' and inspect(root)['generation'] == 9
    assert not list((root / 'EFI/Linux').glob('caihong-*.efi')); journal.close(); passed('pinned stage identity refuses rename and deletion of a replaced pathname')

    root, journal, transaction, tail = setup('journal-fsync-error'); real = jm.os.fsync; calls = [0]
    def durable_error(fd):
        calls[0] += 1
        if calls[0] == 2: raise OSError(errno.EIO, 'controlled journal directory flush failure')
        return real(fd)
    def failed_flush(payload):
        with patch.object(jm.os, 'fsync', durable_error): return acknowledge(root, journal, tail, payload)
    try: execute(root, transaction, failed_flush)
    except OSError as error: assert error.errno == errno.EIO
    else: raise AssertionError('Journal failure authorized stage creation')
    before_mutation(root); journal.close(); passed('journal flush error after record installation still prevents ESP-sandbox stage creation')

    for mode in ['missing-transaction', 'transaction-without-observer']:
        root, journal, transaction, tail = setup(mode)
        try: execute(root, None if mode == 'missing-transaction' else transaction, (lambda _: None) if mode == 'missing-transaction' else None)
        except ValueError: pass
        else: raise AssertionError('Unbound observer accepted')
        before_mutation(root); journal.close(); passed('explicit pairing required: ' + mode)

    shutil.copytree(journal_root, out / 'journal-snapshots')
    (out / 'result.json').write_text(json.dumps({'status': 'PASS', 'count': len(results), 'cases': results,
        'scope': 'Offline file-sandbox publisher and separate tmpfs journal; real C registry writer; no block writes, production enrollment or persistence/power-cut qualification'}, indent=2) + '\n')
    print('PAD2 PUBLISH INTENT TESTS PASS ' + str(len(results)), flush=True)


if __name__ == '__main__': main()

#!/usr/bin/env python3
"""Temporary-root active-index faults; synthetic observations, no native authority."""
import argparse
import errno
import hashlib
import importlib.util
import json
import os
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch


def load(path):
    spec = importlib.util.spec_from_file_location(path.stem.replace('-', '_'), path)
    result = importlib.util.module_from_spec(spec); spec.loader.exec_module(result); return result


def main():
    p = argparse.ArgumentParser(description=__doc__); p.add_argument('--output', type=Path, required=True); a = p.parse_args()
    out = a.output.resolve(); assert str(out).startswith('/tmp/') and os.geteuid() == 0
    out.mkdir(mode=0o700, exist_ok=False); here = Path(__file__).resolve().parent
    ix, ch = load(here / 'update-index.py'), load(here / 'publish-channel.py')
    results, fixtures = [], []

    def passed(name): results.append(name); print('PAD2 INDEX CASE ' + name, flush=True)

    def refused(call):
        try: call()
        except (OSError, ValueError, TypeError): return
        raise AssertionError('Operation unexpectedly accepted')

    def intent(label):
        txn = hashlib.sha256(label.encode()).hexdigest()[:32]
        selected = {'format': ch.protocol.FORMAT, 'event': 'stage_create', 'transaction': txn, 'target': 'caihong-index-fixture-' + '1' * 16 + '.efi',
                    'image_sha256': '1' * 64, 'image_bytes': 4096, 'installation': 'caihong', 'release': 'index-fixture',
                    'identity': {'partition': 16, 'start': 100000, 'size': 1000000, 'guid': '13583fae-a3f9-57f3-a971-76d7154ed8f5'}}
        return {'transaction': txn, 'boot_id': ix.boot_id(), 'enrollment_sha256': '2' * 64, 'old_registry': {'generation': 9, 'sha256': '3' * 64}, 'publish_selection': selected}

    def setup(label):
        root = out / label; root.mkdir(mode=0o700)
        lease_dir, store = root / 'lease', root / 'state'; lease_dir.mkdir(mode=0o700); store.mkdir(mode=0o700)
        device = root.stat().st_dev
        lease = ch.journal_module.Journal(lease_dir, '0' * 32, device, device + 1, create=True)
        item = SimpleNamespace(root=root, store=store, lease=lease, device=device, index=ix.ActiveIndex(store, lease, device, device+1, initialize=True), intent=intent(label), owner=None)
        fixtures.append(item); return item

    def reopen(f):
        f.index.close(); f.index = ix.ActiveIndex(f.store, f.lease, f.device, f.device+1); return f.index.inspect()

    def arm(f):
        assert not (f.root / 'journal').exists()
        result = f.index.arm(f.intent, f.index.inspect()['snapshot'])
        assert result['durable'] and result['write_authorized'] is False
        return result

    def observed(f):
        return {'boot_id': ix.boot_id(), 'enrollment_sha256': f.intent['enrollment_sha256'],
                'publication': {'outcome': 'committed', 'registry_generation': 10, 'registry_sha256': '4' * 64, 'image_sha256': '1' * 64},
                'restoration': {k: True for k in ('partition_readonly', 'no_writable_mount', 'health_verified', 'readonly_mount_verified')}}

    def journal(f, *, terminal=True, details=None):
        path = f.root / 'journal'; path.mkdir(mode=0o700)
        f.owner = ch.PublicationOwner.from_lease(f.lease, path, f.intent['transaction'], f.device, f.device+1, create_journal=True)
        first = f.owner.journal.append('intent', f.intent if details is None else details, 0, ch.journal_module.ZERO)
        if terminal:
            f.owner.journal.append('cleanup_verified', {'intent_sha256': ix.sha(f.intent), 'observation': observed(f)}, 1, first['record']['checksum'])
        return f.owner.journal

    def retire(f, callback=None, **kwargs):
        return f.index.retire(f.owner.journal, callback or (lambda: observed(f)), f.index.inspect()['snapshot'], **kwargs)

    f = setup('normal'); arm(f); j = journal(f); calls = []
    def observe():
        assert f.lease.inspect()['write_authorized'] is False and f.owner.check()['tail'] == j.inspect()['tail']
        calls.append(True); return observed(f)
    done = retire(f, observe)
    assert done['durable'] and done['write_authorized'] is False and len(calls) == 2
    state = reopen(f); assert state['active'] is None and f.intent['transaction'] in state['completed']
    assert not state['recovery_required'] and not state['write_authorized']
    f.index.arm(intent('next-transaction'), state['snapshot']); assert f.index.inspect()['active']['intent']['transaction'] != f.intent['transaction']
    passed('arm before journal, transferred held lease, two terminal observations, receipt then retirement, next transaction')

    f = setup('uncommitted-normal'); arm(f); j = journal(f, terminal=False); value = observed(f)
    value['publication'] = {'outcome': 'not_committed', 'registry_generation': 9, 'registry_sha256': '3' * 64, 'image_sha256': None}
    state = j.inspect(); j.append('cleanup_verified', {'intent_sha256': ix.sha(f.intent), 'observation': value}, len(state['records']), state['tail'])
    result = retire(f, lambda: value)
    assert result['receipt']['observed']['publication']['outcome'] == 'not_committed' and f.index.inspect()['active'] is None
    passed('verified cleanup can retire an uncommitted attempt while preserving prior registry outcome')

    f = setup('unresolved'); arm(f); before = f.index.inspect()['snapshot']
    refused(lambda: f.index.arm(intent('blocked'), before)); state = reopen(f)
    assert state['recovery_required'] and state['active']['intent'] == f.intent
    assert f.index.arm(f.intent, state['snapshot'])['already_armed']
    passed('unresolved transaction survives reopen and blocks a different update; identical current-boot arm can reflush')

    for role in ('active', 'completed'):
        for point in ('created', 'written', 'file_flushed', 'before_install', 'installed', 'directory_flushed'):
            f = setup(role + '-' + point)
            if role == 'completed': arm(f); journal(f)
            def cut(event, selected=role + '_' + point):
                if event == selected: raise OSError(errno.EIO, 'controlled boundary failure')
            if role == 'active': refused(lambda: f.index.arm(f.intent, f.index.inspect()['snapshot'], checkpoint=cut))
            else: refused(lambda: retire(f, checkpoint=cut))
            assert f.index.failed; state = reopen(f)
            if point in ('created', 'written', 'file_flushed', 'before_install'):
                assert len(state['pending']) == 1
                f.index.discard_pending(state['snapshot']); state = f.index.inspect()
            else:
                assert not state['pending']
                assert (state['active'] is not None) if role == 'active' else f.intent['transaction'] in state['completed']
            if role == 'active':
                f.index.arm(f.intent, state['snapshot']); assert f.index.inspect()['active']['intent'] == f.intent
            else:
                assert state['active'] is not None
                retire(f); assert f.index.inspect()['active'] is None
            passed('observed failure/reopen/recovery at ' + role + '_' + point)

    for point in ('active_unlinked', 'retirement_flushed'):
        f = setup(point); arm(f); journal(f)
        def cut(event):
            if event == point: raise OSError(errno.EIO, point)
        refused(lambda: retire(f, checkpoint=cut)); state = reopen(f)
        assert state['active'] is None and f.intent['transaction'] in state['completed']
        refused(lambda: f.index.arm(f.intent, state['snapshot']))
        reopen(f); f.index.arm(intent('after-' + point), f.index.inspect()['snapshot'])
        passed('lost retirement acknowledgement at ' + point + ' preserves receipt and forbids transaction-ID reuse')

    for number in (1, 2):
        f = setup('fsync-' + str(number)); real = ix.os.fsync; count = [0]
        def fail(fd):
            count[0] += 1
            if count[0] == number: raise OSError(errno.EIO, 'controlled fsync failure')
            return real(fd)
        with patch.object(ix.os, 'fsync', fail): refused(lambda: f.index.arm(f.intent, f.index.inspect()['snapshot']))
        state = reopen(f)
        if state['pending']: f.index.discard_pending(state['snapshot'])
        f.index.arm(f.intent, f.index.inspect()['snapshot'])
        passed('file/directory fsync failure is not acknowledged: call ' + str(number))

    f = setup('short-write'); real = ix.os.write
    with patch.object(ix.os, 'write', lambda fd, block: real(fd, block[:7])): arm(f)
    assert f.index.inspect()['active']['intent'] == f.intent
    passed('short writes complete exact bounded active record')
    f = setup('zero-write')
    with patch.object(ix.os, 'write', return_value=0): refused(lambda: arm(f))
    state = reopen(f); assert len(state['pending']) == 1 and state['active'] is None
    passed('zero write preserves unpublished evidence without activation')

    f = setup('stale-boot'); old_boot = '00000000-0000-4000-8000-000000000001'; f.intent['boot_id'] = old_boot
    with patch.object(ix, 'boot_id', return_value=old_boot): arm(f); journal(f)
    calls = []
    refused(lambda: retire(f, lambda: calls.append(True))); assert not calls
    reopen(f); assert not f.index.inspect()['same_boot']; retire(f, allow_recovery=True)
    passed('stale boot stops before observation; explicit recovery requires fresh current-boot observation')

    for field in ('partition_readonly', 'no_writable_mount', 'health_verified', 'readonly_mount_verified'):
        f = setup('bad-' + field); arm(f); journal(f); bad = observed(f); bad['restoration'][field] = False
        refused(lambda: retire(f, lambda: bad)); state = reopen(f)
        assert state['active'] is not None and not state['completed']
        passed('unverified ' + field + ' preserves unresolved active state')
    f = setup('truthy-restoration'); arm(f); journal(f); bad = observed(f); bad['restoration']['health_verified'] = 1
    refused(lambda: retire(f, lambda: bad)); assert reopen(f)['active'] is not None
    passed('numeric truthy restoration is refused')

    for mode in ('enrollment', 'image', 'old-registry', 'unknown-outcome', 'wrong-boot'):
        f = setup('observation-' + mode); arm(f); journal(f); bad = observed(f)
        if mode == 'enrollment': bad['enrollment_sha256'] = '5' * 64
        if mode == 'image': bad['publication']['image_sha256'] = '5' * 64
        if mode == 'old-registry': bad['publication'].update(outcome='not_committed', image_sha256=None)
        if mode == 'unknown-outcome': bad['publication']['outcome'] = 'unknown'
        if mode == 'wrong-boot': bad['boot_id'] = old_boot
        refused(lambda: retire(f, lambda: bad)); assert reopen(f)['active'] is not None
        passed('mismatched observation refuses retirement: ' + mode)

    f = setup('changed-observation'); arm(f); journal(f); calls = []
    def changed():
        calls.append(True); value = observed(f)
        if len(calls) == 2: value['publication']['registry_sha256'] = '6' * 64
        return value
    refused(lambda: retire(f, changed)); state = reopen(f)
    assert state['active'] is not None and f.intent['transaction'] in state['completed']
    retire(f); assert f.index.inspect()['active'] is None
    passed('changed second observation keeps active plus immutable receipt; fresh matching recovery can finish')

    f = setup('receipt-removed'); arm(f); journal(f); calls = []
    def remove_receipt():
        calls.append(True)
        if len(calls) == 2: (f.store / ('completed-' + f.intent['transaction'] + '.json')).unlink()
        return observed(f)
    refused(lambda: retire(f, remove_receipt)); state = reopen(f)
    assert state['active'] is not None and not state['completed']
    retire(f); assert f.index.inspect()['active'] is None
    passed('receipt disappearing during second observation prevents active unlink; fresh recovery can reinstall receipt')

    f = setup('journal-mutation'); arm(f); j = journal(f)
    def mutate():
        state = j.inspect(); j.append('unexpected', {}, len(state['records']), state['tail']); return observed(f)
    refused(lambda: retire(f, mutate)); state = reopen(f)
    assert state['active'] is not None and not state['completed']
    passed('journal mutation during observation prevents completion receipt')

    f = setup('no-terminal'); arm(f); journal(f, terminal=False)
    refused(lambda: retire(f)); assert reopen(f)['active'] is not None
    passed('initial intent alone cannot retire an update')
    f = setup('wrong-initial-journal'); arm(f); journal(f, details={'different': True})
    refused(lambda: retire(f)); assert reopen(f)['active'] is not None
    passed('terminal journal with wrong initial intent cannot retire active transaction')

    for mode in ('checksum', 'noncanonical', 'duplicate', 'truncated', 'symlink', 'hardlink', 'mode', 'owner'):
        f = setup('corrupt-' + mode); arm(f); path = f.store / 'active.json'; raw = path.read_bytes(); path.chmod(0o600)
        if mode == 'checksum': value = json.loads(raw); value['checksum'] = 'f' * 64; path.write_bytes(ix.jm.canonical(value) + b'\n')
        if mode == 'noncanonical': path.write_bytes(b' ' + raw)
        if mode == 'duplicate': path.write_bytes(raw[:-2] + b',"format":"PAD2-ACTIVE-UPDATE-1"}\n')
        if mode == 'truncated': path.write_bytes(raw[:30])
        path.chmod(0o400)
        if mode == 'symlink': saved = f.root / 'original'; path.rename(saved); path.symlink_to(saved)
        if mode == 'hardlink': os.link(path, f.root / 'alias')
        if mode == 'mode': path.chmod(0o644)
        if mode == 'owner': os.chown(path, 65534, 65534)
        refused(f.index.inspect); assert f.index.failed
        passed('corrupt/untrusted active record rejected: ' + mode)

    f = setup('directory-replaced'); f.store.rename(f.root / 'old-state'); f.store.mkdir(mode=0o700)
    refused(f.index.inspect); assert f.lease.inspect()['records'] == []
    passed('replaced index directory refuses use without releasing borrowed lease')
    f = setup('bad-directory-mode'); f.index.close(); f.store.chmod(0o755)
    refused(lambda: ix.ActiveIndex(f.store, f.lease, f.device, f.device+1))
    refused(lambda: ch.journal_module.Journal(f.root / 'lease', '0' * 32, f.device, f.device+1))
    passed('constructor failure preserves the separate caller-held lease')

    f = setup('pending-cas')
    def stop(event):
        if event == 'active_written': raise OSError(errno.EIO, 'cut')
    refused(lambda: f.index.arm(f.intent, f.index.inspect()['snapshot'], checkpoint=stop)); state = reopen(f)
    path = f.store / state['pending'][0]['name']; path.write_bytes(b'changed')
    refused(lambda: f.index.discard_pending(state['snapshot'])); assert path.read_bytes() == b'changed'
    passed('changed pending snapshot cannot be discarded')

    f = setup('collision')
    def collide(event):
        if event == 'active_before_install':
            path = f.store / 'active.json'; path.write_bytes(b'foreign evidence'); path.chmod(0o400)
    refused(lambda: f.index.arm(f.intent, f.index.inspect()['snapshot'], checkpoint=collide))
    assert (f.store / 'active.json').read_bytes() == b'foreign evidence'
    passed('no-replace install preserves a colliding active file')

    f = setup('capacity'); fake = ix.envelope(ix.COMPLETED, {'transaction': 'a'*32, 'active_checksum': 'b'*64, 'journal_tail': 'c'*64, 'observed': observed(f)})
    path = f.store / ('completed-' + 'a'*32 + '.json'); path.write_bytes(ix.jm.canonical(fake)+b'\n'); path.chmod(0o400)
    with patch.object(ix, 'MAX_RECEIPTS', 1): refused(lambda: arm(f))
    assert not (f.store / 'active.json').exists()
    passed('receipt capacity stops before activation; no automatic history deletion')

    f = setup('factory-failure'); bad_path = f.root / 'absent'
    refused(lambda: ch.PublicationOwner.from_lease(f.lease, bad_path, f.intent['transaction'], f.device, f.device+1))
    assert not f.lease.inspect()['records']; f.index.arm(f.intent, f.index.inspect()['snapshot'])
    passed('failed owner transfer retains caller lease and index usability')

    f = setup('duplicate-owner'); arm(f); journal(f, terminal=False)
    next_path = f.root / 'second-journal'; next_path.mkdir(mode=0o700)
    refused(lambda: ch.PublicationOwner.from_lease(f.lease, next_path, 'b'*32, f.device, f.device+1, create_journal=True))
    assert not (next_path / '.lock').exists() and len(f.owner.check()['records']) == 1
    assert f.index.inspect()['active']['intent'] == f.intent
    passed('already transferred lease cannot attach a second publication owner or close the original owner')

    f = setup('initialization-policy'); arm(f); f.index.close()
    refused(lambda: ix.ActiveIndex(f.store, f.lease, f.device, f.device+1, initialize=True))
    refused(lambda: ix.ActiveIndex(f.store, f.lease, f.device, f.device))
    assert not f.lease.inspect()['records']
    passed('initialization refuses nonempty state and same root/ESP device without releasing lease')

    for f in fixtures:
        f.index.close()
        if f.owner is not None: f.owner.close()
        else: f.lease.close()
    report = {'status': 'PASS', 'count': len(results), 'cases': results, 'scope': __doc__,
              'limits': 'Synthetic callback data is not native storage verification. No physical device, live write enablement, full phase coordinator, persistent-power-cut or namespace proxy qualification.'}
    (out / 'result.json').write_text(json.dumps(report, indent=2)+'\n')


if __name__ == '__main__': main()

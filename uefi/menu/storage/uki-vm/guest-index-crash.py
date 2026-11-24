#!/usr/bin/env python3
"""Abrupt ext4 active-index cuts. Synthetic terminal facts, no ESP or native proof."""
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import time

ARM_POINTS = tuple('active_' + p for p in ('created', 'written', 'file_flushed', 'before_install', 'installed', 'directory_flushed')) + ('arm_returned',)
RETIRE_POINTS = tuple('completed_' + p for p in ('created', 'written', 'file_flushed', 'before_install', 'installed', 'directory_flushed')) + ('active_unlinked', 'retirement_flushed', 'retire_returned')
POINTS = ARM_POINTS + RETIRE_POINTS


def load(name):
    spec = importlib.util.spec_from_file_location(name.replace('-', '_'), '/app/' + name + '.py')
    result = importlib.util.module_from_spec(spec); spec.loader.exec_module(result); return result


def main():
    assert os.getuid() == 0 and os.uname().release == '7.3.0-camerapm'
    assert Path('/proc/device-tree/model').read_bytes().rstrip(b'\0') == b'linux,dummy-virt'
    for suffix, expected in [('serial', 'PAD2_JOURNAL_ONLY'), ('size', '262144'), ('queue/logical_block_size', '4096')]:
        assert Path('/sys/block/vda', suffix).read_text().strip() == expected
    args = dict(item.split('=', 1) for item in Path('/proc/cmdline').read_text().split() if '=' in item)
    point = args['pad2.cut']; assert point in POINTS
    recovering, repeat = args.get('pad2.journal.recover') == '1', args.get('pad2.index.repeat') == '1'
    ix, ch = load('update-index'), load('publish-channel')
    if not recovering:
        subprocess.run(['/usr/sbin/mkfs.ext4', '-F', '-b', '4096', '-E', 'lazy_itable_init=0,lazy_journal_init=0', '/dev/vda'], check=True)
    subprocess.run(['mount', '-t', 'ext4', '-o', 'rw,nosuid,nodev,noexec', '/dev/vda', '/journal-root'], check=True)
    root = Path('/journal-root'); lease_path, store, journal_path = root / 'lease', root / 'state', root / 'journal'
    if not recovering:
        lease_path.mkdir(mode=0o700); store.mkdir(mode=0o700)
        txn = 'a9' * 16
        selected = {'format': ch.protocol.FORMAT, 'event': 'stage_create', 'transaction': txn, 'target': 'caihong-index-fixture-' + '1'*16 + '.efi',
                    'image_sha256': '1'*64, 'image_bytes': 4096, 'installation': 'caihong', 'release': 'index-fixture',
                    'identity': {'partition': 16, 'start': 100000, 'size': 1000000, 'guid': '13583fae-a3f9-57f3-a971-76d7154ed8f5'}}
        intent = {'transaction': txn, 'boot_id': ix.boot_id(), 'enrollment_sha256': '2'*64,
                  'old_registry': {'generation': 9, 'sha256': '3'*64}, 'publish_selection': selected}
        (root / 'intent.fixture.json').write_text(json.dumps(intent))
        (root / 'accepted.fixture').write_bytes(b'accepted boot entry unchanged')
    else:
        intent = json.loads((root / 'intent.fixture.json').read_text())
    device = root.stat().st_dev; forbidden = Path('/app').stat().st_dev; assert device != forbidden
    lease = ch.journal_module.Journal(lease_path, '0'*32, device, forbidden, create=not recovering)
    index = ix.ActiveIndex(store, lease, device, forbidden, initialize=not recovering); owner = None

    def observed():
        return {'boot_id': ix.boot_id(), 'enrollment_sha256': intent['enrollment_sha256'],
                'publication': {'outcome': 'not_committed', 'registry_generation': 9, 'registry_sha256': '3'*64, 'image_sha256': None},
                'restoration': {k: True for k in ('partition_readonly', 'no_writable_mount', 'health_verified', 'readonly_mount_verified')}}

    def open_journal(create):
        if create: journal_path.mkdir(mode=0o700)
        value = ch.PublicationOwner.from_lease(lease, journal_path, intent['transaction'], device, forbidden, create_journal=create)
        if create:
            first = value.journal.append('intent', intent, 0, ch.journal_module.ZERO)
            value.journal.append('cleanup_verified', {'intent_sha256': ix.sha(intent), 'observation': observed()}, 1, first['record']['checksum'])
        return value

    def cut(event):
        if event == point:
            print('PAD2 INDEX CUT READY ' + point, flush=True)
            while True: time.sleep(1)

    if not recovering:
        if point in ARM_POINTS:
            os.sync(); print('PAD2 INDEX BASELINE VERIFIED', flush=True)
            index.arm(intent, index.inspect()['snapshot'], checkpoint=cut); cut('arm_returned')
        else:
            index.arm(intent, index.inspect()['snapshot']); owner = open_journal(True)
            os.sync(); print('PAD2 INDEX BASELINE VERIFIED', flush=True)
            index.retire(owner.journal, observed, index.inspect()['snapshot'], checkpoint=cut); cut('retire_returned')
        raise AssertionError('Requested cut not reached')

    before = index.inspect(); txn = intent['transaction']
    assert before['write_authorized'] is False
    if before['active'] is not None:
        assert not index.armed_in_this_session(before['active']['checksum'])
    if repeat:
        assert before['active'] is None and not before['pending']
    else:
        if point in ('active_directory_flushed', 'arm_returned'): assert before['active'] is not None
        if point in RETIRE_POINTS and before['active'] is None: assert txn in before['completed'], 'Lost active state without durable receipt'
        if point in ('completed_directory_flushed', 'active_unlinked', 'retirement_flushed', 'retire_returned'): assert txn in before['completed']
        if point in ('retirement_flushed', 'retire_returned'): assert before['active'] is None
    if before['pending']:
        index.discard_pending(before['snapshot'])
    current = index.inspect(); blocked_new_transaction = False
    if current['active'] is not None:
        assert not current['same_boot'] and current['active']['intent'] == intent
        new = json.loads(json.dumps(intent)); new['transaction'] = 'b8'*16; new['publish_selection']['transaction'] = new['transaction']; new['boot_id'] = ix.boot_id()
        try: index.arm(new, current['snapshot'])
        except ValueError: blocked_new_transaction = True
        else: raise AssertionError('New update replaced unresolved active state')
        index.close(); index = ix.ActiveIndex(store, lease, device, forbidden)
        owner = open_journal(not journal_path.exists())
        # A stale boot must refuse before invoking any native-style observer.
        try: index.retire(owner.journal, lambda: (_ for _ in ()).throw(AssertionError('Stale boot unexpectedly observed')), index.inspect()['snapshot'])
        except ValueError: pass
        else: raise AssertionError('Stale transaction silently resumed')
        index.close(); index = ix.ActiveIndex(store, lease, device, forbidden)
        index.retire(owner.journal, observed, index.inspect()['snapshot'], allow_recovery=True)
    final = index.inspect(); assert final['active'] is None and not final['pending']
    assert (root / 'accepted.fixture').read_bytes() == b'accepted boot entry unchanged'
    index.close()
    if owner: owner.close()
    else: lease.close()
    subprocess.run(['umount', '/journal-root'], check=True)
    check = subprocess.run(['/usr/sbin/e2fsck', '-f', '-n', '/dev/vda'], capture_output=True, text=True)
    assert check.returncode == 0, check.stdout + check.stderr
    print('PAD2_INDEX_RECOVERY ' + json.dumps({'status': 'INDEX CRASH RECOVERY PASS', 'point': point, 'repeat': repeat,
          'before': before, 'final': final, 'new_transaction_blocked': blocked_new_transaction,
          'clean_unmounted_check': {'returncode': check.returncode, 'output': check.stdout + check.stderr},
          'scope': 'ext4 index crash and metadata recovery only; synthetic callback, no ESP/native storage verification or write authority'}), flush=True)


if __name__ == '__main__': main()

#!/usr/bin/env python3
"""Disposable ext4 VM journal cuts; never an updater or physical-disk tool."""
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import time

TXN = 'a7' * 16
DETAILS = {'scope': 'disposable ext4 VM', 'payload': 'preserve accepted boot entry'}
NEXT = {'stage': '.pad2-stage-vm-only.tmp', 'scope': 'intent only; no ESP writes'}
POINTS = ('created', 'written', 'file_flushed', 'before_install', 'installed', 'directory_flushed', 'returned')


def emit(label, value):
    print(label + ' ' + json.dumps(value, sort_keys=True), flush=True)


def main():
    assert os.getuid() == 0 and os.uname().release == '7.3.0-camerapm'
    assert Path('/proc/device-tree/model').read_bytes().rstrip(b'\0') == b'linux,dummy-virt'
    assert Path('/sys/block/vda/serial').read_text().strip() == 'PAD2_JOURNAL_ONLY'
    assert Path('/sys/block/vda/size').read_text().strip() == '262144'
    assert Path('/sys/block/vda/queue/logical_block_size').read_text().strip() == '4096'
    args = dict(item.split('=', 1) for item in Path('/proc/cmdline').read_text().split() if '=' in item)
    point, recovering = args['pad2.cut'], args.get('pad2.journal.recover') == '1'
    assert point in POINTS
    spec = importlib.util.spec_from_file_location('journal', '/app/update-journal.py')
    jm = importlib.util.module_from_spec(spec); spec.loader.exec_module(jm)
    check = None
    if not recovering:
        subprocess.run(['/usr/sbin/mkfs.ext4', '-F', '-b', '4096', '-E', 'lazy_itable_init=0,lazy_journal_init=0', '-L', 'PAD2JOURNAL', '/dev/vda'], check=True)
    else:
        # Observational check, before the explicitly permitted replay on this
        # disposable COPY. Never repair the preserved original crash image.
        result = subprocess.run(['/usr/sbin/e2fsck', '-f', '-n', '/dev/vda'], capture_output=True, text=True)
        check = {'returncode': result.returncode, 'output': result.stdout + result.stderr}
        emit('PAD2_JOURNAL_PRE_REPLAY_CHECK', check)
        assert result.returncode in (0, 4), check
    subprocess.run(['mount', '-t', 'ext4', '-o', 'rw,nosuid,nodev,noexec', '/dev/vda', '/journal-root'], check=True)
    root = Path('/journal-root'); path = root / 'transaction'
    if not recovering:
        path.mkdir(mode=0o700)
    journal = jm.Journal(path, TXN, root.stat().st_dev, Path('/app').stat().st_dev, create=not recovering)
    if not recovering:
        first = journal.append('intent', DETAILS, 0, jm.ZERO)['record']
        os.sync()  # Establish the old durable prefix before testing append 1.
        emit('PAD2_JOURNAL_BASELINE', first)

        def cut(name):
            if name == point:
                print('PAD2 JOURNAL CUT READY ' + point, flush=True)
                while True:
                    time.sleep(1)

        answer = journal.append('stage_create_intent', NEXT, 1, first['checksum'], checkpoint=cut)
        assert answer['durable'] and not answer['already_recorded']
        cut('returned')
        raise AssertionError('Requested cut not reached')

    state = journal.inspect()
    assert state['write_authorized'] is False and len(state['records']) in (1, 2)
    first = state['records'][0]
    expected = {'format': jm.FORMAT, 'transaction': TXN, 'sequence': 0, 'previous': jm.ZERO, 'event': 'intent', 'details': DETAILS}
    assert {k: v for k, v in first.items() if k != 'checksum'} == expected
    assert len(state['pending']) <= 1 and all(p['sequence'] == 1 for p in state['pending'])
    if len(state['records']) == 2:
        second = state['records'][1]
        assert second['event'] == 'stage_create_intent' and second['details'] == NEXT
        assert not state['pending']
    # Completion of directory fsync must preserve the newly published name.
    if point in ('directory_flushed', 'returned'):
        assert len(state['records']) == 2 and not state['pending']
    observed = json.loads(json.dumps(state))
    if state['pending']:
        state = journal.discard_pending(state['snapshot'])
        assert not state['pending'] and len(state['records']) == 1
    answer = journal.append('stage_create_intent', NEXT, 1, first['checksum'])
    assert answer['durable'] and answer['already_recorded'] == (len(observed['records']) == 2)
    final = journal.inspect()
    assert len(final['records']) == 2 and not final['pending'] and final['records'][0] == first
    journal.close()
    subprocess.run(['umount', '/journal-root'], check=True)
    checked = subprocess.run(['/usr/sbin/e2fsck', '-f', '-n', '/dev/vda'], capture_output=True, text=True)
    assert checked.returncode == 0, checked.stdout + checked.stderr
    emit('PAD2_JOURNAL_RECOVERY', {'point': point, 'status': 'PERSISTENT JOURNAL RECOVERY PASS',
         'before_explicit_recovery': observed, 'after_recovery': final,
         'append_result': answer, 'pre_replay_check': check,
         'clean_unmounted_check': {'returncode': checked.returncode, 'output': checked.stdout + checked.stderr},
         'scope': 'ext4 replay and journal-only recovery on a disposable crash-image copy; no ESP or physical storage'})


if __name__ == '__main__':
    main()

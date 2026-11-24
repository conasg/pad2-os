#!/usr/bin/env python3
"""Real fork/socket/pidfd/journal tests. Offline fixtures, never live devices."""
import argparse
import array
import errno
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import select
import shutil
import signal
import socket
import subprocess
import time
import traceback
from unittest.mock import patch


def load(path):
    spec = importlib.util.spec_from_file_location(path.stem.replace('-', '_'), path)
    result = importlib.util.module_from_spec(spec); spec.loader.exec_module(result); return result


def close_others(keep):
    for name in os.listdir('/proc/self/fd'):
        fd = int(name)
        if fd > 2 and fd not in keep:
            try: os.close(fd)
            except OSError as e:
                if e.errno != errno.EBADF: raise


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--image', type=Path, required=True); p.add_argument('--output', type=Path, required=True)
    p.add_argument('--writer', type=Path); p.add_argument('--writer-sha256')
    p.add_argument('--pid-namespace-probe', action='store_true')
    p.add_argument('--with-index', action='store_true')
    a = p.parse_args(); out = a.output.resolve()
    assert str(out).startswith('/tmp/') and os.geteuid() == 0 and signal.getsignal(signal.SIGCHLD) == signal.SIG_DFL
    out.mkdir(exist_ok=False); here = Path(__file__).resolve().parent
    ch, pub, entries = [load(here / (name + '.py')) for name in ('publish-channel', 'publish-uki-offline', 'managed-entries')]
    journals = Path('/dev/shm') / (out.name + '-journals'); journals.mkdir(mode=0o700)
    lease = journals / 'global-lease'; lease.mkdir(mode=0o700)
    assert journals.stat().st_dev != out.stat().st_dev
    writer = out / 'writer'
    if a.writer:
        assert a.writer_sha256 and hashlib.sha256(a.writer.read_bytes()).hexdigest() == a.writer_sha256
        shutil.copyfile(a.writer, writer); writer.chmod(0o755)
    else:
        assert a.writer_sha256 is None
        subprocess.run(['clang', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-g', str(here / 'boot-store-tool.c'), '-o', str(writer)], check=True)
    image = out / 'approved.efi'; shutil.copyfile(a.image, image); sha = hashlib.sha256(image.read_bytes()).hexdigest()
    identity = {'partition': 16, 'start': 100000, 'size': 1000000, 'guid': '13583fae-a3f9-57f3-a971-76d7154ed8f5'}
    initial = entries.encode({'timeout': 5, 'entries': [{'number': 0, 'label': 'Android', 'kind': 'android'}, {'number': 1, 'label': 'Previous Linux', 'kind': 'linux'}]}, 9)
    results = []; initialized = False

    def passed(name): results.append(name); print('PAD2 CHANNEL CASE ' + name, flush=True)

    def setup(label, indexed=False):
        nonlocal initialized
        txn = hashlib.sha256(label.encode()).hexdigest()[:32]; path = journals / label
        root = out / label; (root / 'EFI/Linux').mkdir(parents=True); (root / 'EFI/PAD2').mkdir()
        (root / '.pad2-offline-esp.json').write_text(json.dumps({'format': 'PAD2-OFFLINE-ESP-1', 'identity': identity})); (root / '.pad2-update.lock').touch()
        (root / 'EFI/PAD2/BOOT0.BIN').write_bytes(initial); (root / 'EFI/PAD2/BOOT1.BIN').write_bytes(bytes(65536)); (root / 'EFI/Linux/OLD.BIN').write_bytes(b'accepted sentinel')
        approved = {'format': ch.protocol.FORMAT, 'event': 'stage_create', 'transaction': txn, 'target': 'caihong-vm-protocol-fixture-' + sha[:16] + '.efi', 'image_sha256': sha,
                    'image_bytes': image.stat().st_size, 'installation': 'caihong', 'release': 'vm-protocol-fixture', 'identity': identity}
        index = None
        if indexed:
            ix = load(here / 'update-index.py')
            held = ch.journal_module.Journal(lease, '0'*32, journals.stat().st_dev, root.stat().st_dev, create=not initialized)
            store = journals / (label + '-index'); store.mkdir(mode=0o700)
            index = ix.ActiveIndex(store, held, journals.stat().st_dev, root.stat().st_dev, initialize=True)
            old = registry(root); old_slot = (root / ('EFI/PAD2/BOOT' + str(old['slot']) + '.BIN')).read_bytes()
            initial_intent = {'transaction': txn, 'boot_id': ix.boot_id(), 'enrollment_sha256': '2'*64,
                              'old_registry': {'generation': old['generation'], 'sha256': hashlib.sha256(old_slot).hexdigest()}, 'publish_selection': approved}
            assert not path.exists()
            index.arm(initial_intent, index.inspect()['snapshot'])
            assert not path.exists() and index.inspect()['active']['intent'] == initial_intent
            path.mkdir(mode=0o700)
            owner = ch.PublicationOwner.from_lease(held, path, txn, journals.stat().st_dev, root.stat().st_dev, create_journal=True)
        else:
            path.mkdir(mode=0o700)
            owner = ch.PublicationOwner(lease, path, txn, journals.stat().st_dev, root.stat().st_dev, create_lease=not initialized, create_journal=True)
            initial_intent = {'publish_selection': approved, 'scope': 'offline tests'}
        initialized = True
        owner.journal.append('intent', initial_intent, 0, ch.journal_module.ZERO)
        return root, owner, approved, index

    def registry(root):
        return json.loads(subprocess.check_output([str(writer), '--inspect', str(root / 'EFI/PAD2/BOOT0.BIN'), str(root / 'EFI/PAD2/BOOT1.BIN')], text=True))

    def unchanged(root):
        assert (root / 'EFI/PAD2/BOOT0.BIN').read_bytes() == initial and registry(root)['generation'] == 9
        assert (root / 'EFI/Linux/OLD.BIN').read_bytes() == b'accepted sentinel'
        assert not list((root / 'EFI/Linux').glob('.pad2-stage-*')) and not list((root / 'EFI/Linux').glob('caihong-*.efi'))

    def run(mode, publish=False, indexed=False):
        root, owner, approved, index = setup(mode, indexed); txn = approved['transaction']
        request = dict(approved, stage='.pad2-stage-' + txn + '-' + '1' * 24 + '.tmp')
        if mode == 'restart-tail':
            state = owner.check(); owner.journal.append('stage_create_intent', request, 1, state['tail'])
        session = hashlib.sha256(('session-' + mode).encode()).hexdigest()
        broker, worker = ch.socket_pair(); parent_handle = os.pidfd_open(os.getpid())
        gate_r, gate_w = os.pipe2(os.O_CLOEXEC); report_r, report_w = os.pipe2(os.O_CLOEXEC)
        child = os.fork()
        if child == 0:
            try:
                close_others({worker.fileno(), parent_handle, gate_r, report_w})
                assert os.read(gate_r, 1) == b'1'; os.close(gate_r)
                ep = ch.Endpoint(worker, parent_handle, session); os.close(parent_handle)
                # All inherited lease/journal descriptions were closed.
                for name in os.listdir('/proc/self/fd'):
                    try: target = os.readlink('/proc/self/fd/' + name)
                    except FileNotFoundError: continue
                    assert str(journals) not in target, target
                client = ch.Client(ep, txn, timeout=0.3 if mode == 'worker-timeout' else 4)
                answer = {'success': False}
                try:
                    if publish:
                        result = pub.publish(root, image, sha, 'caihong', 'vm-protocol-fixture', 'Channel Linux', identity, writer, intent=client, transaction=txn)
                        answer = {'success': True, 'result': result}
                    elif mode in ('normal', 'replay', 'restart-tail', 'changed-stage'):
                        first = client(request); second = client(request) if mode == 'replay' else None
                        if mode == 'changed-stage':
                            changed = dict(request, stage='.pad2-stage-' + txn + '-' + '2' * 24 + '.tmp')
                            client(changed)
                        answer = {'success': True, 'ack': first, 'second_ack': second}
                    else:
                        payload = json.loads(json.dumps(request))
                        frame = {'format': ch.FORMAT, 'session': session, 'kind': 'request', 'sequence': 0, 'payload': payload}
                        if mode == 'legacy-phase-request':
                            frame['payload'] = {'format': 'PAD2-PHASE-CHECKPOINT-1', 'transaction': txn, 'event': 'existing_image_verified', 'evidence': {'target': approved['target'], 'image_sha256': sha, 'image_bytes': image.stat().st_size, 'directory_flushed': True}}
                        if mode == 'wrong-session': frame['session'] = 'f' * 64
                        if mode == 'wrong-sequence': frame['sequence'] = 1
                        if mode == 'boolean-sequence': frame['sequence'] = False
                        if mode == 'extra-field': frame['permission'] = True
                        if mode == 'wrong-image': payload['image_sha256'] = 'f' * 64; payload['target'] = 'caihong-vm-protocol-fixture-' + 'f' * 16 + '.efi'
                        if mode == 'wrong-partition': payload['identity']['partition'] += 1
                        if mode == 'wrong-transaction': payload['transaction'] = 'e' * 32; payload['stage'] = '.pad2-stage-' + 'e' * 32 + '-' + '1' * 24 + '.tmp'
                        raw = ch.protocol.canonical(frame)
                        if mode == 'invalid-json': raw = b'not JSON'
                        if mode == 'duplicate-key': raw = raw[:-1] + b',"sequence":0}'
                        if mode == 'noncanonical': raw += b'\n'
                        if mode == 'oversize': raw = b'x' * (ch.MAX_PACKET + 2)
                        if mode == 'inherited-sender':
                            grandchild = os.fork()
                            if grandchild == 0:
                                try:
                                    try: ep._check()
                                    except ValueError: pass
                                    else: os._exit(98)
                                    ep.socket.send(raw); os._exit(0)
                                except BaseException: os._exit(99)
                            assert os.waitpid(grandchild, 0)[1] == 0
                        elif mode in ('rights', 'rights-overflow'):
                            fd = os.open('/dev/null', os.O_RDONLY | os.O_CLOEXEC)
                            ep.socket.sendmsg([raw], [(socket.SOL_SOCKET, socket.SCM_RIGHTS, array.array('i', [fd] * (80 if mode == 'rights-overflow' else 1)))]); os.close(fd)
                        else:
                            ep.socket.send(raw)
                        ack = ep.receive('ack', 0, ep.deadline(0.3 if mode == 'worker-timeout' else 4))
                        ch.protocol.validate_ack(request, ack)
                        answer = {'success': True, 'ack': ack}
                except (OSError, ValueError, TimeoutError) as e:
                    answer = {'success': False, 'error': type(e).__name__ + ': ' + str(e)}
                ep.close(); os.write(report_w, json.dumps(answer).encode()); os.close(report_w); os._exit(0)
            except BaseException:
                traceback.print_exc(); os._exit(99)
        worker.close(); os.close(parent_handle); os.close(gate_r); os.close(report_w)
        pidfd = os.pidfd_open(child); ep = None; broker_error = None; responses = []
        try:
            ep = ch.Endpoint(broker, pidfd, session)
            os.write(gate_w, b'1'); os.close(gate_w); gate_w = -1
            before_fds = len(os.listdir('/proc/self/fd'))
            if mode == 'worker-timeout':
                time.sleep(0.4)
            elif mode == 'closed-channel':
                ep.close()
            else:
                try:
                    selected = dict(approved, image_sha256='f' * 64, target='caihong-vm-protocol-fixture-' + 'f' * 16 + '.efi') if mode == 'initial-selection' else approved
                    server = ch.Server(ep, owner, selected)
                    if mode in ('lost-ack', 'lost-ack-publisher'):
                        with patch.object(ep, 'send', side_effect=OSError(errno.EPIPE, 'controlled lost acknowledgement')): server.serve_once()
                    elif mode == 'journal-fsync':
                        with patch.object(ch.journal_module.os, 'fsync', side_effect=OSError(errno.EIO, 'controlled journal flush')): server.serve_once()
                    else:
                        responses.append(server.serve_once())
                        if mode in ('replay', 'changed-stage'): responses.append(server.serve_once())
                except (OSError, ValueError, TimeoutError) as e:
                    broker_error = type(e).__name__ + ': ' + str(e)
                if mode in ('rights', 'rights-overflow'):
                    assert ep.socket is None and ep.peer == -1
                    assert len(os.listdir('/proc/self/fd')) == before_fds - 2
                if broker_error is not None: ep.close()
            poll = select.poll(); poll.register(report_r, select.POLLIN)
            assert poll.poll(5000), 'Worker report timed out'
            data = os.read(report_r, 65536); assert data, 'Worker exited without report'
            result = json.loads(data)
            got, status = os.waitpid(child, 0); expected_child, child = child, -1
            assert got == expected_child and status == 0
            if mode in ('normal', 'replay', 'restart-tail', 'actual-publisher', 'indexed-publisher'):
                assert result['success'] and broker_error is None
                assert len(owner.check()['records']) == 2
                if mode == 'replay': assert responses[1]['journal_result']['already_recorded']
                if mode == 'restart-tail': assert responses[0]['journal_result']['already_recorded']
                if publish:
                    assert registry(root)['generation'] == 10 and registry(root)['order'] == [0, 1, 2]
                    assert hashlib.sha256((root / 'EFI/Linux' / approved['target']).read_bytes()).hexdigest() == sha
                    assert not list((root / 'EFI/Linux').glob('.pad2-stage-*'))
                    if index is not None:
                        ix = load(here / 'update-index.py')
                        active_intent = index.inspect()['active']['intent']
                        def observed_index():
                            owner.check(); assert index.inspect()['active']['intent'] == active_intent
                            view = registry(root)
                            selected = (root / ('EFI/PAD2/BOOT' + str(view['slot']) + '.BIN')).read_bytes(); assert len(selected) == 65536
                            assert view['generation'] == 10 and hashlib.sha256((root / 'EFI/Linux' / approved['target']).read_bytes()).hexdigest() == sha
                            return {'boot_id': ix.boot_id(), 'enrollment_sha256': active_intent['enrollment_sha256'],
                                    'publication': {'outcome': 'committed', 'registry_generation': view['generation'], 'registry_sha256': hashlib.sha256(selected).hexdigest(), 'image_sha256': sha},
                                    'restoration': {k: True for k in ('partition_readonly', 'no_writable_mount', 'health_verified', 'readonly_mount_verified')}}
                        terminal = observed_index(); state = owner.check()
                        owner.journal.append('cleanup_verified', {'intent_sha256': ix.sha(active_intent), 'observation': terminal}, len(state['records']), state['tail'])
                        result['index_completion'] = index.retire(owner.journal, observed_index, index.inspect()['snapshot'])
                        result['index_observation_scope'] = 'Actual offline selected registry/payload; synthetic restoration fields, no native storage authority'
                        assert index.inspect()['active'] is None and txn in index.inspect()['completed']
                else: unchanged(root)
            else:
                assert not result['success'], result
                if mode not in ('worker-timeout', 'closed-channel'): assert broker_error is not None
                unchanged(root)
                if mode in ('lost-ack', 'lost-ack-publisher', 'changed-stage'): assert len(owner.check()['records']) == 2
                elif mode == 'journal-fsync': assert owner.journal.failed
                else: assert len(owner.check()['records']) == 1
            (out / (mode + '.json')).write_text(json.dumps({'mode': mode, 'worker': result, 'broker_error': broker_error, 'responses': responses}, indent=2) + '\n')
        finally:
            if child > 0:
                signal.pidfd_send_signal(pidfd, signal.SIGKILL); os.waitpid(child, 0)
            if ep is not None: ep.close()
            else: broker.close()
            for fd in (pidfd, report_r, gate_w):
                if fd >= 0: os.close(fd)
            if index is not None: index.close()
            owner.close()
        passed(mode)

    for mode in ('normal', 'replay', 'restart-tail', 'changed-stage', 'initial-selection', 'legacy-phase-request', 'wrong-session', 'wrong-sequence', 'boolean-sequence', 'extra-field', 'wrong-image', 'wrong-partition', 'wrong-transaction', 'invalid-json', 'duplicate-key', 'noncanonical', 'oversize', 'inherited-sender', 'rights', 'rights-overflow', 'lost-ack', 'journal-fsync', 'worker-timeout', 'closed-channel'):
        run(mode)
    run('actual-publisher', publish=True)
    run('lost-ack-publisher', publish=True)
    if a.with_index: run('indexed-publisher', publish=True, indexed=True)

    root, owner, approved, _ = setup('lease-contention')
    second = journals / 'competing'; second.mkdir(mode=0o700)
    try:
        ch.PublicationOwner(lease, second, 'a' * 32, journals.stat().st_dev, root.stat().st_dev, create_journal=True)
    except BlockingIOError: pass
    else: raise AssertionError('Competing owner accepted')
    assert not (second / '.lock').exists()
    rd, wr = os.pipe2(os.O_CLOEXEC); child = os.fork()
    if child == 0:
        try:
            close_others({wr})
            try: ch.PublicationOwner(lease, second, 'a' * 32, journals.stat().st_dev, root.stat().st_dev, create_journal=True)
            except BlockingIOError: os.write(wr, b'blocked'); os._exit(0)
            os._exit(99)
        except BaseException: traceback.print_exc(); os._exit(99)
    handle = os.pidfd_open(child); os.close(wr)
    poll = select.poll(); poll.register(handle, select.POLLIN)
    try:
        if not poll.poll(5000): signal.pidfd_send_signal(handle, signal.SIGKILL)
        assert os.waitpid(child, 0)[1] == 0 and os.read(rd, 128) == b'blocked'
    finally: os.close(rd); os.close(handle)
    assert not (second / '.lock').exists()
    owner.close()
    with ch.PublicationOwner(lease, second, 'a' * 32, journals.stat().st_dev, root.stat().st_dev, create_journal=True) as next_owner:
        assert not next_owner.check()['records']
    passed('global live lease excludes independent descriptions and a separate process before journal creation; release permits next owner')

    for value in (0, -1, float('nan'), float('inf'), True, 61):
        try: ch.Endpoint.deadline(value)
        except ValueError: pass
        else: raise AssertionError('Unbounded timeout accepted')
    passed('invalid timeout and numeric boolean refused')

    for kind in ('stream', 'no-credentials', 'self-pidfd', 'not-pidfd', 'bad-session'):
        pair = socket.socketpair(socket.AF_UNIX, socket.SOCK_STREAM) if kind == 'stream' else ch.socket_pair()
        if kind == 'no-credentials': pair[0].setsockopt(socket.SOL_SOCKET, socket.SO_PASSCRED, 0)
        fd = os.open('/dev/null', os.O_RDONLY) if kind == 'not-pidfd' else os.pidfd_open(os.getpid())
        try:
            try: ch.Endpoint(pair[0], fd, 'bad' if kind == 'bad-session' else 'a' * 64)
            except (ValueError, OSError): pass
            else: raise AssertionError('Invalid endpoint accepted: ' + kind)
        finally:
            pair[0].close(); pair[1].close(); os.close(fd)
    passed('wrong socket type, missing credentials, self/nonprocess handle and bad session refused')

    pair = ch.socket_pair(); gate_r, gate_w = os.pipe2(os.O_CLOEXEC)
    child = os.fork()
    if child == 0:
        close_others({gate_r}); os.read(gate_r, 1); os._exit(0)
    handle = os.pidfd_open(child); os.close(gate_r); os.write(gate_w, b'1'); os.close(gate_w)
    polled = select.poll(); polled.register(handle, select.POLLIN); assert polled.poll(5000)
    try:
        try: ch.Endpoint(pair[0], handle, 'b' * 64)
        except ValueError: pass
        else: raise AssertionError('Exited process handle accepted')
    finally:
        pair[0].close(); pair[1].close(); os.close(handle); assert os.waitpid(child, 0)[1] == 0
    passed('exited unreaped peer detected through pidfd before accepting channel')

    if a.pid_namespace_probe:
        # Explicit negative integration test, restricted to the dummy VM. The
        # production namespace proxy must solve this translation boundary.
        assert Path('/proc/device-tree/model').read_bytes().rstrip(b'\0') == b'linux,dummy-virt'
        import ctypes
        broker, inner = ch.socket_pair(); outside = os.pidfd_open(os.getpid()); rd, wr = os.pipe2(os.O_CLOEXEC)
        wrapper = os.fork()
        if wrapper == 0:
            try:
                close_others({inner.fileno(), outside, wr})
                libc = ctypes.CDLL(None, use_errno=True)
                assert libc.unshare(0x20020000) == 0, ctypes.get_errno()  # CLONE_NEWPID | CLONE_NEWNS
                assert libc.mount(None, b'/', None, (1 << 18) | (1 << 14), None) == 0, ctypes.get_errno()  # MS_PRIVATE | MS_REC
                namespace_init = os.fork()
                if namespace_init == 0:
                    assert os.getpid() == 1
                    inherited = dict(line.split(':', 1) for line in Path('/proc/self/fdinfo/' + str(outside)).read_text().splitlines() if ':' in line)
                    assert int(inherited['Pid'].strip()) > 0
                    assert os.stat('/proc/1/ns/pid').st_ino != os.stat('/proc/self/ns/pid').st_ino
                    try: ch.Endpoint(inner.dup(), outside, 'd' * 64)
                    except ValueError as error:
                        assert 'procfs PID namespace' in str(error)
                    else: os._exit(97)
                    subprocess.run(['mount', '-t', 'proc', '-o', 'nosuid,nodev,noexec', 'proc', '/proc'], check=True)
                    assert os.stat('/proc/1/ns/pid').st_ino == os.stat('/proc/self/ns/pid').st_ino
                    fields = dict(line.split(':', 1) for line in Path('/proc/self/fdinfo/' + str(outside)).read_text().splitlines() if ':' in line)
                    assert int(fields['Pid'].strip()) == 0
                    try: ch.Endpoint(inner, outside, 'd' * 64)
                    except ValueError as error:
                        assert 'visible' in str(error)
                    else: os._exit(98)
                    os.write(wr, b'outside-PID-zero-refused'); os._exit(0)
                assert os.waitpid(namespace_init, 0)[1] == 0; os._exit(0)
            except BaseException: traceback.print_exc(); os._exit(99)
        handle = os.pidfd_open(wrapper); inner.close(); os.close(outside); os.close(wr)
        poll = select.poll(); poll.register(handle, select.POLLIN)
        try:
            if not poll.poll(5000): signal.pidfd_send_signal(handle, signal.SIGKILL)
            assert os.waitpid(wrapper, 0)[1] == 0 and os.read(rd, 128) == b'outside-PID-zero-refused'
        finally: os.close(handle); os.close(rd); broker.close()
        passed('actual PID namespace rejects inherited outer procfs; private remount reports external broker PID zero and is refused')

    report = {'status': 'PASS', 'cases': results, 'count': len(results), 'scope': __doc__,
              'limits': 'Ordinary container filesystems and trusted fork workers; no PID/mount namespace proxy, whole-tree supervision, persistent active index, full phase coordinator, physical enrollment, live write enablement or storage durability claim.'}
    (out / 'result.json').write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__': main()

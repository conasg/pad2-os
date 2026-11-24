#!/usr/bin/env python3
"""Durable active-update index under an independently held live lease.

Storage/policy primitive only: no device opens, write enablement, mount, repair,
PID adoption or CLI. Retirement requires a trusted coordinator's fresh owned
storage observation callback; journal/index JSON is not storage authority.
"""
import importlib.util
import errno
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import stat
import uuid


def load(name):
    spec = importlib.util.spec_from_file_location(name.replace('-', '_'), Path(__file__).with_name(name + '.py'))
    module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module); return module


jm, protocol = load('update-journal'), load('publish-intent')
ACTIVE = 'PAD2-ACTIVE-UPDATE-1'
COMPLETED = 'PAD2-COMPLETED-UPDATE-1'
MAX_RECEIPTS = 1024
DONE_NAME = re.compile(r'completed-([0-9a-f]{32})\.json')
PENDING_NAME = re.compile(r'\.pending-(active|completed)-([0-9a-f]{32})-[0-9a-f]{24}\.json')


class IndexError(ValueError):
    pass


def boot_id():
    return valid_uuid(Path('/proc/sys/kernel/random/boot_id').read_text().strip())


def valid_uuid(value):
    if type(value) is not str or str(uuid.UUID(value)) != value:
        raise IndexError('Canonical boot UUID required')
    return value


def sha(value):
    return hashlib.sha256(jm.canonical(value)).hexdigest()


def digest(value):
    if type(value) is not str or not re.fullmatch('[0-9a-f]{64}', value):
        raise IndexError('Full checksum required')
    return value


def transaction(value):
    if type(value) is not str or not re.fullmatch('[0-9a-f]{32}', value):
        raise IndexError('Transaction ID required')
    return value


def generation(value):
    if type(value) is not int or not 1 <= value < 1 << 64:
        raise IndexError('Registry generation required')
    return value


def validate_intent(value):
    keys = {'transaction', 'boot_id', 'enrollment_sha256', 'old_registry', 'publish_selection'}
    if type(value) is not dict or set(value) != keys: raise IndexError('Invalid initial intent fields')
    txn = transaction(value['transaction']); valid_uuid(value['boot_id']); digest(value['enrollment_sha256'])
    old = value['old_registry']
    if type(old) is not dict or set(old) != {'generation', 'sha256'}: raise IndexError('Invalid prior registry')
    generation(old['generation']); digest(old['sha256'])
    selected = value['publish_selection']
    if type(selected) is not dict or 'stage' in selected: raise IndexError('Stage is not selected before its intent')
    protocol.validate(dict(selected, stage='.pad2-stage-' + txn + '-' + '0' * 24 + '.tmp'))
    if selected['transaction'] != txn: raise IndexError('Selected transaction mismatch')
    if len(jm.canonical(value)) > 8192: raise IndexError('Initial intent exceeds bound')
    return value


def envelope(format_name, fields):
    body = dict(fields, format=format_name)
    return dict(body, checksum=sha(body))


def observation_shape(value):
    if type(value) is not dict or set(value) != {'boot_id', 'enrollment_sha256', 'publication', 'restoration'}:
        raise IndexError('Invalid fresh observation fields')
    valid_uuid(value['boot_id'])
    digest(value['enrollment_sha256'])
    pub, restored = value['publication'], value['restoration']
    if type(pub) is not dict or set(pub) != {'outcome', 'registry_generation', 'registry_sha256', 'image_sha256'}:
        raise IndexError('Invalid publication observation')
    generation(pub['registry_generation']); digest(pub['registry_sha256'])
    if pub['outcome'] == 'committed': digest(pub['image_sha256'])
    elif pub['outcome'] != 'not_committed' or pub['image_sha256'] is not None: raise IndexError('Invalid publication outcome data')
    if type(restored) is not dict or set(restored) != {'partition_readonly', 'no_writable_mount', 'health_verified', 'readonly_mount_verified'} or any(v is not True for v in restored.values()):
        raise IndexError('Storage restoration has not been verified')
    return value


def observation(value, intent):
    """Check returned DATA, not the coordinator's native binding or truth."""
    observation_shape(value)
    if value['enrollment_sha256'] != intent['enrollment_sha256']: raise IndexError('Enrollment observation mismatch')
    pub = value['publication']
    if pub['outcome'] == 'not_committed':
        if pub['registry_generation'] != intent['old_registry']['generation'] or pub['registry_sha256'] != intent['old_registry']['sha256'] or pub['image_sha256'] is not None:
            raise IndexError('Uncommitted observation must preserve prior registry')
    elif pub['outcome'] == 'committed':
        if pub['image_sha256'] != intent['publish_selection']['image_sha256'] or pub['registry_generation'] < intent['old_registry']['generation']:
            raise IndexError('Committed observation must bind selected referenced image')
        if pub['registry_generation'] == intent['old_registry']['generation'] and pub['registry_sha256'] != intent['old_registry']['sha256']:
            raise IndexError('Equal generations disagree on registry')
    else: raise IndexError('Publication outcome remains uncertain')
    return value


def semantic_observation(value):
    return {k: v for k, v in value.items() if k != 'boot_id'}


class ActiveIndex:
    def __init__(self, directory, lease, expected_device, forbidden_device, *, initialize=False):
        self.directory = os.fspath(directory); self.lease = lease
        self.device = expected_device; self.fd = -1; self.failed = False
        self._live_arm_checksum = None
        self.creator = (os.getpid(), os.stat('/proc/self/ns/pid').st_ino)
        if type(expected_device) is not int or type(forbidden_device) is not int or expected_device < 0 or forbidden_device < 0 or expected_device == forbidden_device:
            raise IndexError('Independent root/ESP filesystem binding required')
        if not os.path.isabs(self.directory) or os.path.realpath(self.directory) != self.directory:
            raise IndexError('Index directory must be canonical')
        if type(initialize) is not bool: raise IndexError('Explicit initialization policy required')
        try:
            self.fd = os.open(self.directory, jm.DIR); self.original = os.fstat(self.fd)
            state = self._inspect()
            if initialize:
                if state['active'] or state['completed'] or state['pending']: raise IndexError('New index directory must be empty')
                parent = os.open('..', jm.DIR, dir_fd=self.fd)
                try:
                    held, node = os.fstat(parent), os.stat(os.path.dirname(self.directory), follow_symlinks=False)
                    if held.st_dev != self.device or (held.st_dev, held.st_ino) != (node.st_dev, node.st_ino): raise IndexError('Index parent binding differs')
                    os.fsync(self.fd); os.fsync(parent); self._binding()
                finally: os.close(parent)
                # Caller still establishes durable higher ancestors.
        except BaseException:
            self.close(); raise

    def close(self):
        fd, self.fd = self.fd, -1
        self._live_arm_checksum = None
        if fd >= 0: os.close(fd)
        # The live lease is borrowed, never closed or downgraded here.

    def __enter__(self): return self
    def __exit__(self, *_): self.close()

    def armed_in_this_session(self, checksum):
        """Runtime ordering witness only; never native write permission."""
        self._binding()
        return self._live_arm_checksum == digest(checksum)

    def withdraw_publication(self):
        self._live_arm_checksum = None

    def _binding(self):
        if self.failed or self.fd < 0 or (os.getpid(), os.stat('/proc/self/ns/pid').st_ino) != self.creator:
            raise IndexError('Index closed, failed or inherited; reopen under owned lease')
        lease = self.lease.inspect()
        if self.lease.transaction != '0' * 32 or self.lease.device != self.device or lease['records'] or lease['pending']:
            raise IndexError('Expected empty held global lease')
        held, node = os.fstat(self.fd), os.stat(self.directory, follow_symlinks=False)
        if not stat.S_ISDIR(held.st_mode) or held.st_uid != 0 or held.st_dev != self.device or stat.S_IMODE(held.st_mode) != 0o700:
            raise IndexError('Untrusted index directory profile')
        if (held.st_dev, held.st_ino) != (self.original.st_dev, self.original.st_ino) or (held.st_dev, held.st_ino, held.st_uid, held.st_mode) != (node.st_dev, node.st_ino, node.st_uid, node.st_mode):
            raise IndexError('Index directory binding changed')

    def _names(self):
        fd = os.open('.', jm.DIR, dir_fd=self.fd)
        try:
            if (os.fstat(fd).st_dev, os.fstat(fd).st_ino) != (self.original.st_dev, self.original.st_ino): raise IndexError('Index scan binding changed')
            # Bound the scan itself, not only the resulting in-memory list.
            names = []
            with os.scandir(fd) as items:
                for item in items:
                    names.append(item.name)
                    if len(names) > MAX_RECEIPTS + 9: raise IndexError('Index exceeds entry bound')
            return names
        finally: os.close(fd)

    def _read(self, name, pending=False):
        fd = os.open(name, os.O_RDONLY | jm.FILE, dir_fd=self.fd)
        try:
            first = os.fstat(fd)
            if not stat.S_ISREG(first.st_mode) or first.st_uid != 0 or first.st_nlink != 1 or first.st_dev != self.device or stat.S_IMODE(first.st_mode) not in ({0o400, 0o600} if pending else {0o400}) or not 0 <= first.st_size <= jm.MAX_BYTES:
                raise IndexError('Untrusted index file profile')
            raw = os.pread(fd, jm.MAX_BYTES + 1, 0); last = os.fstat(fd)
            node = os.stat(name, dir_fd=self.fd, follow_symlinks=False)
            profile = lambda s: (s.st_dev, s.st_ino, s.st_mode, s.st_uid, s.st_nlink, s.st_size, s.st_mtime_ns, s.st_ctime_ns)
            if len(raw) != first.st_size or profile(first) != profile(last) or profile(last) != profile(node):
                raise IndexError('Index file changed during observation')
            return raw
        finally: os.close(fd)

    @staticmethod
    def _decode(raw):
        value = json.loads(raw.decode('ascii'), object_pairs_hook=jm.unique_pairs)
        if type(value) is not dict or jm.canonical(value) + b'\n' != raw or value.get('checksum') != sha({k: v for k, v in value.items() if k != 'checksum'}):
            raise IndexError('Index encoding/checksum mismatch')
        return value

    def _inspect(self):
        self._binding(); active, completed, pending = None, {}, []
        for name in self._names():
            if name == 'active.json':
                value = self._decode(self._read(name))
                if set(value) != {'format', 'intent', 'checksum'} or value['format'] != ACTIVE: raise IndexError('Invalid active envelope')
                validate_intent(value['intent']); active = value
            elif match := DONE_NAME.fullmatch(name):
                value = self._decode(self._read(name))
                if set(value) != {'format', 'transaction', 'active_checksum', 'journal_tail', 'observed', 'checksum'} or value['format'] != COMPLETED or value['transaction'] != match[1]:
                    raise IndexError('Invalid completion envelope')
                transaction(value['transaction']); digest(value['active_checksum']); digest(value['journal_tail'])
                # Historical receipts cannot by themselves enroll a device or
                # authenticate their retired intent. Fully bind the current one
                # below; retain bounded canonical historical data as evidence.
                observation_shape(value['observed']); completed[match[1]] = value
            elif match := PENDING_NAME.fullmatch(name):
                raw = self._read(name, True)
                pending.append({'name': name, 'role': match[1], 'transaction': match[2], 'sha256': hashlib.sha256(raw).hexdigest()})
            else: raise IndexError('Unknown index directory entry')
        if len(completed) > MAX_RECEIPTS or len(pending) > 8: raise IndexError('Index capacity exceeded')
        if active and (receipt := completed.get(active['intent']['transaction'])):
            if receipt['active_checksum'] != active['checksum']: raise IndexError('Completion conflicts with active intent')
            observation(receipt['observed'], active['intent'])
        pending.sort(key=lambda p: p['name']); self._binding()
        snapshot = sha({'active': active['checksum'] if active else None, 'completed': {k: v['checksum'] for k, v in completed.items()}, 'pending': pending})
        return {'active': active, 'completed': completed, 'pending': pending, 'snapshot': snapshot,
                'same_boot': active['intent']['boot_id'] == boot_id() if active else None,
                'recovery_required': bool(active or pending), 'write_authorized': False}

    def inspect(self):
        try: return self._inspect()
        except BaseException: self.failed = True; raise

    def _install(self, role, txn, value, checkpoint):
        name = 'active.json' if role == 'active' else 'completed-' + txn + '.json'
        temporary = '.pending-' + role + '-' + txn + '-' + secrets.token_hex(12) + '.json'
        raw = jm.canonical(value) + b'\n'
        if len(raw) > jm.MAX_BYTES: raise IndexError('Index record exceeds bound')
        fd = os.open(temporary, os.O_RDWR | os.O_CREAT | os.O_EXCL | jm.FILE, 0o600, dir_fd=self.fd)
        try:
            checkpoint(role + '_created'); block = memoryview(raw)
            while block:
                n = os.write(fd, block)
                if not n: raise OSError(errno.EIO, 'Zero-length index write')
                block = block[n:]
            checkpoint(role + '_written'); os.fchmod(fd, 0o400); os.fsync(fd); checkpoint(role + '_file_flushed')
            if os.pread(fd, jm.MAX_BYTES + 1, 0) != raw: raise IndexError('Index file readback mismatch')
            self._binding(); checkpoint(role + '_before_install')
            node, held = os.stat(temporary, dir_fd=self.fd, follow_symlinks=False), os.fstat(fd)
            if not stat.S_ISREG(node.st_mode) or node.st_nlink != 1 or (node.st_dev, node.st_ino) != (held.st_dev, held.st_ino):
                raise IndexError('Owned index temporary was replaced')
            jm.no_replace(self.fd, temporary, name); checkpoint(role + '_installed')
            os.fsync(self.fd); checkpoint(role + '_directory_flushed'); self._binding()
            installed = os.stat(name, dir_fd=self.fd, follow_symlinks=False); held = os.fstat(fd)
            if (installed.st_dev, installed.st_ino) != (held.st_dev, held.st_ino) or self._read(name) != raw:
                raise IndexError('Installed index identity/readback mismatch')
        finally: os.close(fd)

    def _reflush(self, name):
        raw = self._read(name); fd = os.open(name, os.O_RDONLY | jm.FILE, dir_fd=self.fd)
        try:
            # Recheck the pathname after flushing; no use of a readback alone
            # as proof that a replacement file was durably installed.
            before = os.fstat(fd); os.fsync(fd); after = os.stat(name, dir_fd=self.fd, follow_symlinks=False)
            if (before.st_dev, before.st_ino) != (after.st_dev, after.st_ino): raise IndexError('Index reflush identity differs')
        finally: os.close(fd)
        os.fsync(self.fd); self._binding()
        if self._read(name) != raw: raise IndexError('Index reflush readback differs')

    def arm(self, intent, expected_snapshot, *, checkpoint=lambda _: None):
        try:
            validate_intent(intent); intent = validate_intent(json.loads(jm.canonical(intent)))
            if intent['boot_id'] != boot_id(): raise IndexError('New intent must belong to this boot')
            state = self._inspect()
            if state['snapshot'] != digest(expected_snapshot) or state['pending']: raise IndexError('Index CAS conflict or pending record')
            value = envelope(ACTIVE, {'intent': intent}); txn = intent['transaction']
            if txn in state['completed']: raise IndexError('Transaction already completed; never reuse its ID')
            if state['active'] is not None:
                if state['active'] != value: raise IndexError('Unresolved active transaction blocks a new update')
                self._reflush('active.json'); already = True
            else:
                if len(state['completed']) >= MAX_RECEIPTS: raise IndexError('Receipt archive maintenance required before another update')
                self._install('active', txn, value, checkpoint); already = False
                self._live_arm_checksum = value['checksum']
            return {'active': value, 'durable': True, 'already_armed': already, 'write_authorized': False}
        except BaseException: self.failed = True; raise

    def discard_pending(self, expected_snapshot):
        try:
            state = self._inspect()
            if state['snapshot'] != digest(expected_snapshot): raise IndexError('Pending index snapshot changed')
            for item in state['pending']:
                if item['role'] == 'active' and state['active'] is not None: raise IndexError('Unexpected active temporary beside an active intent')
                if item['role'] == 'completed' and (state['active'] is None or state['active']['intent']['transaction'] != item['transaction'] or item['transaction'] in state['completed']):
                    raise IndexError('Completion temporary has no matching unresolved active intent')
            for item in state['pending']:
                if hashlib.sha256(self._read(item['name'], True)).hexdigest() != item['sha256']: raise IndexError('Pending index record changed')
                os.unlink(item['name'], dir_fd=self.fd)
            os.fsync(self.fd); return self._inspect()
        except BaseException: self.failed = True; raise

    def retire(self, journal, observe, expected_snapshot, *, allow_recovery=False, checkpoint=lambda _: None):
        """Retire only after terminal journal + two fresh owned observations.

        observe() is TRUSTED COORDINATOR CODE, not a JSON report adapter. It
        must retain/revalidate the enrolled native owner and perform qualified
        health/protection/mount observation. This module checks its data but
        cannot make a synthetic callback into physical storage verification.
        """
        try:
            if not callable(observe) or type(allow_recovery) is not bool: raise IndexError('Fresh owned observer and explicit recovery policy required')
            state = self._inspect(); active = state['active']
            if state['snapshot'] != digest(expected_snapshot) or active is None or state['pending']: raise IndexError('Expected unresolved active state without pending files')
            intent = active['intent']; txn = intent['transaction']
            if not state['same_boot'] and not allow_recovery: raise IndexError('Stale boot requires explicit recovery and fresh binding')
            js = journal.inspect()
            if journal.device != self.device or journal.transaction != txn or js['pending'] or len(js['records']) < 2 or js['records'][0]['details'] != intent:
                raise IndexError('Held journal does not bind this active transaction')
            last = js['records'][-1]; details = last['details']
            if last['event'] != 'cleanup_verified' or set(details) != {'intent_sha256', 'observation'} or details['intent_sha256'] != sha(intent):
                raise IndexError('Terminal cleanup journal record required')
            prior = observation(details['observation'], intent)
            current = observation(json.loads(jm.canonical(observe())), intent)
            if current['boot_id'] != boot_id() or semantic_observation(prior) != semantic_observation(current): raise IndexError('Fresh storage/publication observation differs from terminal journal')
            self._binding()
            if journal.inspect()['snapshot'] != js['snapshot']: raise IndexError('Journal changed during terminal observation')
            receipt = state['completed'].get(txn)
            if receipt:
                if receipt['journal_tail'] != js['tail'] or semantic_observation(receipt['observed']) != semantic_observation(current): raise IndexError('Installed receipt conflicts with terminal state')
                self._reflush('completed-' + txn + '.json')
            else:
                receipt = envelope(COMPLETED, {'transaction': txn, 'active_checksum': active['checksum'], 'journal_tail': js['tail'], 'observed': current})
                self._install('completed', txn, receipt, checkpoint)
            again = observation(json.loads(jm.canonical(observe())), intent)
            if again != current or journal.inspect()['snapshot'] != js['snapshot']: raise IndexError('Terminal state changed before retirement')
            expected_completed = dict(state['completed']); expected_completed[txn] = receipt
            ready = self._inspect()
            if ready['active'] != active or ready['completed'] != expected_completed or ready['pending']:
                raise IndexError('Active intent or durable receipt set changed before retirement')
            self.withdraw_publication()
            os.unlink('active.json', dir_fd=self.fd); checkpoint('active_unlinked')
            os.fsync(self.fd); checkpoint('retirement_flushed'); final = self._inspect()
            if final['active'] is not None or final['completed'] != expected_completed or final['pending']: raise IndexError('Retirement readback differs')
            return {'receipt': receipt, 'durable': True, 'write_authorized': False}
        except BaseException: self.failed = True; raise

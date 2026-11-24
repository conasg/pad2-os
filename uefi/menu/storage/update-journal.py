#!/usr/bin/env python3
"""Linux root-filesystem journal primitive, not a live updater.

    Immutable bounded records, chained checksums and explicit append CAS.
    Caller independently binds the root filesystem and forbidden ESP device,
    owns the overall update/device locks and provides application semantics.
    An inspected prefix is neither rollback proof nor write authorization.
    No block-device opens, mount, repair, ESP writes, PID signalling or CLI.
"""
import ctypes
import errno
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import stat
import sys

FORMAT = 'PAD2-UPDATE-JOURNAL-1'
ZERO = '0' * 64
MAX_RECORDS = 64
MAX_BYTES = 16384
DIR = os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW | os.O_CLOEXEC
FILE = os.O_NOFOLLOW | os.O_CLOEXEC | os.O_NONBLOCK
RECORD = re.compile(r'record-([0-9]{8})\.json')
PENDING = re.compile(r'\.pending-([0-9]{8})-[0-9a-f]{24}\.json')


class JournalError(ValueError):
    pass


def canonical(value):
    return json.dumps(value, sort_keys=True, separators=(',', ':'), ensure_ascii=True, allow_nan=False).encode('ascii')


def bounded(value, depth=0):
    if depth > 8:
        raise JournalError('Journal nesting exceeds bound')
    kind = type(value)
    if kind is str:
        if '\0' in value or len(value.encode('utf-8')) > 1024:
            raise JournalError('Journal string exceeds bound')
    elif kind is int:
        if not -(1 << 63) <= value < 1 << 64:
            raise JournalError('Journal integer exceeds bound')
    elif kind in (bool, type(None)):
        pass
    elif kind is dict:
        if len(value) > 64 or any(type(k) is not str for k in value):
            raise JournalError('Invalid journal object')
        for key, item in value.items():
            bounded(key, depth + 1); bounded(item, depth + 1)
    elif kind is list:
        if len(value) > 64:
            raise JournalError('Journal array exceeds bound')
        for item in value:
            bounded(item, depth + 1)
    else:
        raise JournalError('Unsupported journal value')


def unique_pairs(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise JournalError('Duplicate journal key')
        result[key] = value
    return result


def no_replace(directory, source, target):
    libc = ctypes.CDLL(None, use_errno=True)
    rename = getattr(libc, 'renameat2', None)
    if rename is None:
        raise OSError(errno.ENOSYS, 'renameat2 required; no overwriting fallback')
    rename.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_uint]
    rename.restype = ctypes.c_int
    if rename(directory, os.fsencode(source), directory, os.fsencode(target), 1):
        code = ctypes.get_errno()
        raise OSError(code, os.strerror(code), target)


class Journal:
    def __init__(self, directory, transaction, expected_device, forbidden_device, *, create=False):
        self.directory = os.fspath(directory)
        self.transaction = transaction
        self.device = expected_device
        self.dirfd = self.lockfd = -1
        self.failed = False
        if sys.platform != 'linux' or type(transaction) is not str or not re.fullmatch('[0-9a-f]{32}', transaction):
            raise JournalError('Linux and an explicit transaction identity required')
        if type(expected_device) is not int or type(forbidden_device) is not int or expected_device < 0 or forbidden_device < 0 or expected_device == forbidden_device:
            raise JournalError('Independent root/ESP filesystem binding required')
        if not os.path.isabs(self.directory) or os.path.realpath(self.directory) != self.directory:
            raise JournalError('Journal directory must be canonical')
        self.creator = (os.getpid(), os.stat('/proc/self/ns/pid').st_ino)
        try:
            self.dirfd = os.open(self.directory, DIR)
            self.dirstat = os.fstat(self.dirfd)
            if self.dirstat.st_dev != expected_device or self.dirstat.st_uid != 0 or stat.S_IMODE(self.dirstat.st_mode) != 0o700:
                raise JournalError('Journal requires enrolled private root-owned directory')
            self.lockfd = os.open('.lock', os.O_RDWR | FILE | (os.O_CREAT | os.O_EXCL if create else 0), 0o600, dir_fd=self.dirfd)
            self.lockstat = self._regular(self.lockfd, {0o600}, 0)
            if self.lockstat.st_size:
                raise JournalError('Journal lock must be empty')
            fcntl.flock(self.lockfd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            if create:
                if set(self._list_names()) != {'.lock'}:
                    raise JournalError('New journal directory is not empty')
                os.fsync(self.lockfd); os.fsync(self.dirfd)
                parent = os.open(os.path.dirname(self.directory), DIR)
                try:
                    if os.fstat(parent).st_dev != expected_device:
                        raise JournalError('Journal parent crosses expected root filesystem')
                    os.fsync(parent)
                finally:
                    os.close(parent)
            self._inspect()
        except BaseException:
            self.close()
            raise

    def close(self):
        first = None
        for name in ['lockfd', 'dirfd']:
            fd = getattr(self, name)
            setattr(self, name, -1)
            if fd >= 0:
                try:
                    os.close(fd)
                except OSError as error:
                    if first is None:
                        first = error
        if first is not None:
            raise first

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def _regular(self, fd, modes, limit):
        item = os.fstat(fd)
        if not stat.S_ISREG(item.st_mode) or item.st_uid != 0 or item.st_nlink != 1 or item.st_dev != self.device or stat.S_IMODE(item.st_mode) not in modes or not 0 <= item.st_size <= limit:
            raise JournalError('Untrusted journal file profile')
        return item

    def _list_names(self):
        # A duplicate would share a directory stream/cache. Open a fresh
        # description relative to the pinned inode for every scan (not a new
        # pathname lookup). Overlayfs can retain merged readdir snapshots.
        fd = os.open('.', DIR, dir_fd=self.dirfd)
        try:
            current, held = os.fstat(fd), os.fstat(self.dirfd)
            if (current.st_dev, current.st_ino) != (held.st_dev, held.st_ino):
                raise JournalError('Journal scan directory binding differs')
            return os.listdir(fd)
        finally:
            os.close(fd)

    def _binding(self):
        if self.failed or self.dirfd < 0 or self.lockfd < 0:
            raise JournalError('Journal session closed or failed; reopen and inspect')
        if (os.getpid(), os.stat('/proc/self/ns/pid').st_ino) != self.creator:
            raise JournalError('Journal session cannot be adopted by a forked worker')
        for path, fd, original, directory in [(self.directory, self.dirfd, self.dirstat, None), ('.lock', self.lockfd, self.lockstat, self.dirfd)]:
            node = os.stat(path, dir_fd=directory, follow_symlinks=False)
            held = os.fstat(fd)
            if (node.st_dev, node.st_ino, node.st_mode, node.st_uid, node.st_nlink) != (held.st_dev, held.st_ino, held.st_mode, held.st_uid, held.st_nlink) or (held.st_dev, held.st_ino) != (original.st_dev, original.st_ino):
                raise JournalError('Journal directory or lock binding changed')
        self._regular(self.lockfd, {0o600}, 0)
        current_directory = os.fstat(self.dirfd)
        if current_directory.st_uid != 0 or stat.S_IMODE(current_directory.st_mode) != 0o700:
            raise JournalError('Journal directory permissions changed')

    def _read_file(self, name, pending=False):
        fd = os.open(name, os.O_RDONLY | FILE, dir_fd=self.dirfd)
        try:
            first = self._regular(fd, {0o400, 0o600} if pending else {0o400}, MAX_BYTES)
            raw = os.pread(fd, MAX_BYTES + 1, 0)
            last = os.fstat(fd)
            node = os.stat(name, dir_fd=self.dirfd, follow_symlinks=False)
            if len(raw) != first.st_size or (first.st_dev, first.st_ino, first.st_size, first.st_mode, first.st_mtime_ns, first.st_ctime_ns) != (last.st_dev, last.st_ino, last.st_size, last.st_mode, last.st_mtime_ns, last.st_ctime_ns) or node.st_ino != last.st_ino or node.st_dev != last.st_dev:
                raise JournalError('Journal file changed during observation')
            return raw
        finally:
            os.close(fd)

    def _inspect(self):
        self._binding()
        names = self._list_names()
        if len(names) > MAX_RECORDS + 8:
            raise JournalError('Journal directory exceeds bound')
        records, pending = {}, []
        for name in names:
            if name == '.lock':
                continue
            match = RECORD.fullmatch(name)
            if match:
                sequence = int(match[1])
                if sequence >= MAX_RECORDS:
                    raise JournalError('Record sequence exceeds bound')
                raw = self._read_file(name)
                value = json.loads(raw.decode('ascii'), object_pairs_hook=unique_pairs)
                bounded(value)
                keys = {'format', 'transaction', 'sequence', 'previous', 'event', 'details', 'checksum'}
                if type(value) is not dict or set(value) != keys or value['format'] != FORMAT or value['transaction'] != self.transaction or type(value['sequence']) is not int or value['sequence'] != sequence or type(value['details']) is not dict or type(value['event']) is not str or not re.fullmatch('[a-z][a-z0-9_]{0,47}', value['event']):
                    raise JournalError('Invalid journal record envelope')
                body = {k: v for k, v in value.items() if k != 'checksum'}
                if value['checksum'] != hashlib.sha256(canonical(body)).hexdigest() or canonical(value) + b'\n' != raw:
                    raise JournalError('Journal checksum/canonical encoding differs')
                records[sequence] = value
            elif (match := PENDING.fullmatch(name)):
                raw = self._read_file(name, True)
                pending.append({'name': name, 'sequence': int(match[1]), 'sha256': hashlib.sha256(raw).hexdigest()})
            else:
                raise JournalError('Unknown journal directory entry')
        if sorted(records) != list(range(len(records))):
            raise JournalError('Journal record sequence has a hole')
        chain, previous = [], ZERO
        for sequence in range(len(records)):
            record = records[sequence]
            if record['previous'] != previous or (sequence == 0) != (record['event'] == 'intent'):
                raise JournalError('Journal chain/initial intent differs')
            previous = record['checksum']; chain.append(record)
        pending.sort(key=lambda item: item['name'])
        snapshot = hashlib.sha256(canonical({'records': [r['checksum'] for r in chain], 'pending': pending, 'transaction': self.transaction})).hexdigest()
        self._binding()
        return {'records': chain, 'pending': pending, 'snapshot': snapshot, 'tail': previous,
                'next_sequence': len(chain), 'write_authorized': False,
                'scope': 'Observed journal prefix only; no rollback/device/durability certificate'}

    def inspect(self):
        try:
            return self._inspect()
        except BaseException:
            self.failed = True
            raise

    def append(self, event, details, expected_sequence, expected_previous, *, checkpoint=lambda _: None):
        """CAS append, or re-flush an identical tail after a lost acknowledgement.

        No ack is returned before file and directory fsync. Failure poisons the
        session and preserves any uncertain final/pending record for inspection.
        """
        try:
            if type(event) is not str or not re.fullmatch('[a-z][a-z0-9_]{0,47}', event) or type(details) is not dict or type(expected_sequence) is not int or not 0 <= expected_sequence < MAX_RECORDS or type(expected_previous) is not str or not re.fullmatch('[0-9a-f]{64}', expected_previous):
                raise JournalError('Invalid journal append request')
            bounded(details)
            if len(canonical(details)) > 8192 or (expected_sequence == 0) != (event == 'intent'):
                raise JournalError('Invalid intent/details bound')
            details = json.loads(canonical(details))
            state = self._inspect()
            body = {'format': FORMAT, 'transaction': self.transaction, 'sequence': expected_sequence,
                    'previous': expected_previous, 'event': event, 'details': details}
            record = dict(body, checksum=hashlib.sha256(canonical(body)).hexdigest())
            raw = canonical(record) + b'\n'
            if len(raw) > MAX_BYTES:
                raise JournalError('Journal record exceeds bound')
            name = f'record-{expected_sequence:08d}.json'
            if state['next_sequence'] == expected_sequence + 1 and state['records'][-1] == record and not state['pending']:
                fd = os.open(name, os.O_RDONLY | FILE, dir_fd=self.dirfd)
                try:
                    self._regular(fd, {0o400}, MAX_BYTES); os.fsync(fd)
                finally:
                    os.close(fd)
                os.fsync(self.dirfd); self._binding()
                return {'record': record, 'durable': True, 'already_recorded': True, 'write_authorized': False}
            if state['pending'] or state['next_sequence'] != expected_sequence or state['tail'] != expected_previous:
                raise JournalError('Journal CAS conflict or unpublished pending record')
            temporary = f'.pending-{expected_sequence:08d}-{secrets.token_hex(12)}.json'
            fd = os.open(temporary, os.O_RDWR | os.O_CREAT | os.O_EXCL | FILE, 0o600, dir_fd=self.dirfd)
            try:
                checkpoint('created')
                block = memoryview(raw)
                while block:
                    count = os.write(fd, block)
                    if not count:
                        raise OSError(errno.EIO, 'Zero-length journal write')
                    block = block[count:]
                checkpoint('written'); os.fchmod(fd, 0o400); os.fsync(fd); checkpoint('file_flushed')
                if os.pread(fd, MAX_BYTES + 1, 0) != raw:
                    raise JournalError('Journal readback differs')
            finally:
                os.close(fd)
            self._binding(); checkpoint('before_install')
            no_replace(self.dirfd, temporary, name); checkpoint('installed')
            os.fsync(self.dirfd); checkpoint('directory_flushed'); self._binding()
            if self._read_file(name) != raw:
                raise JournalError('Installed journal record differs')
            return {'record': record, 'durable': True, 'already_recorded': False, 'write_authorized': False}
        except BaseException:
            self.failed = True
            raise

    def discard_pending(self, expected_snapshot):
        """Explicitly discard only unpublished journal temporaries in this
        private locked directory after a fresh snapshot match. Never ESP stages.
        """
        try:
            state = self._inspect()
            if state['snapshot'] != expected_snapshot or any(p['sequence'] != state['next_sequence'] for p in state['pending']):
                raise JournalError('Pending cleanup snapshot/sequence differs')
            for item in state['pending']:
                if hashlib.sha256(self._read_file(item['name'], True)).hexdigest() != item['sha256']:
                    raise JournalError('Pending file changed before discard')
                os.unlink(item['name'], dir_fd=self.dirfd)
            os.fsync(self.dirfd)
            return self._inspect()
        except BaseException:
            self.failed = True
            raise

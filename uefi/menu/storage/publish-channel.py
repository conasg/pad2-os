#!/usr/bin/env python3
"""Owned Linux checkpoint channel and live publication lease primitives.

No listener, device opens, mount, write enablement, process signalling or CLI.
Trusted root supervisor creates unnamed sockets, pins helpers, supplies current
pidfds and independently bound directories. This is not a complete updater.
"""
import array
import importlib.util
import json
import math
import os
from pathlib import Path
import re
import select
import socket
import struct
import time

FORMAT = 'PAD2-PUBLISH-CHANNEL-1'
MAX_PACKET = 8192


def load(name):
    spec = importlib.util.spec_from_file_location(name.replace('-', '_'), Path(__file__).with_name(name + '.py'))
    module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module); return module


protocol, journal_module = load('publish-intent'), load('update-journal')
_PHASE_API = _PHASE_PROTOCOL = None


def phase_api():
    global _PHASE_API
    if _PHASE_API is None: _PHASE_API = load('update-phases')
    return _PHASE_API


def phase_protocol():
    global _PHASE_PROTOCOL
    if _PHASE_PROTOCOL is None: _PHASE_PROTOCOL = load('phase-protocol')
    return _PHASE_PROTOCOL


class ChannelError(ValueError):
    pass


def socket_pair():
    """Enable per-message credentials before either process can enqueue data."""
    pair = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET | socket.SOCK_CLOEXEC)
    try:
        for sock in pair:
            sock.setsockopt(socket.SOL_SOCKET, socket.SO_PASSCRED, 1)
        return pair
    except BaseException:
        for sock in pair: sock.close()
        raise


def creator():
    namespace = os.stat('/proc/self/ns/pid').st_ino
    if os.stat('/proc/1/ns/pid').st_ino != namespace:
        raise ChannelError('procfs PID namespace differs from caller')
    return os.getpid(), namespace


class PublicationOwner:
    """One live owner across journals using an independently fixed lease path.

    The lease directory holds only its persistent empty .lock. Per-transaction
    journals reside elsewhere. No durable active-transaction index or phase
    completion/retirement policy is implemented by this primitive.
    """
    def __init__(self, lease_directory, journal_directory, transaction, expected_device,
                 forbidden_device, *, create_lease=False, create_journal=False):
        self.lease = self.journal = None
        try:
            self.lease = journal_module.Journal(lease_directory, '0' * 32, expected_device, forbidden_device, create=create_lease)
            self._lease_check()
            self.journal = journal_module.Journal(journal_directory, transaction, expected_device, forbidden_device, create=create_journal)
            self.lease._pad2_publication_owner = self
        except BaseException:
            self.close(); raise

    def _lease_check(self):
        if self.lease is None:
            raise ChannelError('Publication lease is closed')
        existing = getattr(self.lease, '_pad2_publication_owner', None)
        if existing is not None and existing is not self:
            raise ChannelError('Lease already belongs to another publication owner')
        state = self.lease.inspect()
        if state['records'] or state['pending']:
            raise ChannelError('Lease directory must not contain journal records')

    @classmethod
    def from_lease(cls, lease, journal_directory, transaction, expected_device,
                   forbidden_device, *, create_journal=False):
        """Transfer an already held lease only after journal binding succeeds.

        Allows durable active-index arming BEFORE transaction journal creation.
        A failed construction leaves the caller's lease held for recovery. The
        index may borrow that same object; it must not close the owner's lease.
        """
        result = cls.__new__(cls); result.lease, result.journal = lease, None
        candidate = None
        try:
            if lease.transaction != '0' * 32 or lease.device != expected_device:
                raise ChannelError('Independent held global lease mismatch')
            result._lease_check()
            candidate = journal_module.Journal(journal_directory, transaction, expected_device, forbidden_device, create=create_journal)
            result.journal = candidate; result.check()
            lease._pad2_publication_owner = result
            return result
        except BaseException:
            result.lease = result.journal = None
            if candidate is not None: candidate.close()
            raise

    def check(self):
        self._lease_check()
        if self.journal is None:
            raise ChannelError('Transaction journal is closed')
        return self.journal.inspect()

    def close(self):
        error = None
        for name in ('journal', 'lease'):
            value = getattr(self, name, None); setattr(self, name, None)
            if value is not None:
                try:
                    if name == 'lease':
                        existing = getattr(value, '_pad2_publication_owner', None)
                        if existing is not None and existing is not self:
                            raise ChannelError('Refusing to close another publication owner lease')
                        if existing is self: del value._pad2_publication_owner
                    value.close()
                except BaseException as exc:
                    if error is None: error = exc
        if error is not None: raise error

    def __enter__(self): return self
    def __exit__(self, *_): self.close()


class Endpoint:
    """Take ownership of one unnamed seqpacket socket; duplicate a live pidfd.

    SO_PEERCRED on a pre-fork socketpair identifies its creator, not necessarily
    the later sender. Require SCM_CREDENTIALS on EVERY received message instead.
    The supplied pidfd must identify the sender in this PID namespace. An outer
    supervisor may bind its owned namespace-init proxy, which relays only its
    owned worker; neither this class nor a saved numeric PID creates that proxy.
    """
    def __init__(self, sock, peer_pidfd, session):
        self.socket, self.peer = sock, -1
        self.failed = False; self.creator = None
        try:
            self.creator = creator()
            if os.geteuid() != 0 or type(session) is not str or not re.fullmatch('[0-9a-f]{64}', session):
                raise ChannelError('Root coordinator and fresh session token required')
            if sock.family != socket.AF_UNIX or sock.getsockopt(socket.SOL_SOCKET, socket.SO_TYPE) != socket.SOCK_SEQPACKET:
                raise ChannelError('Unnamed UNIX sequenced-packet channel required')
            if sock.getsockname() not in ('', b'') or sock.getpeername() not in ('', b''):
                raise ChannelError('Path and abstract socket endpoints are not supported')
            if sock.getsockopt(socket.SOL_SOCKET, socket.SO_PASSCRED) != 1:
                raise ChannelError('Credentials must be enabled before publication')
            self.session = session; self.peer = os.dup(peer_pidfd); os.set_inheritable(self.peer, False)
            if os.readlink('/proc/self/fd/' + str(self.peer)) != 'anon_inode:[pidfd]':
                raise ChannelError('Current owned process handle required')
            fields = dict(line.split(':', 1) for line in Path('/proc/self/fdinfo/' + str(self.peer)).read_text().splitlines() if ':' in line)
            self.peer_pid = int(fields['Pid'].strip())
            if self.peer_pid <= 0 or self.peer_pid == os.getpid():
                raise ChannelError('Peer must be another visible current process')
            self._check()
        except BaseException:
            self.close(); raise

    def _check(self):
        if self.failed or self.peer < 0 or self.socket is None or creator() != self.creator:
            raise ChannelError('Closed, failed or inherited endpoint')
        poll = select.poll(); poll.register(self.peer, select.POLLIN)
        if poll.poll(0):
            raise ChannelError('Owned peer has exited')

    def close(self):
        sock, self.socket = self.socket, None
        peer, self.peer = self.peer, -1
        try:
            if sock is not None: sock.close()
        finally:
            if peer >= 0: os.close(peer)

    def abort(self):
        # Also release descriptors still queued in unread SCM_RIGHTS packets.
        # Poisoning a flag without closing the socket would retain those refs.
        self.failed = True
        self.close()

    def _wait(self, events, deadline):
        while True:
            self._check()
            left = deadline - time.monotonic()
            if left <= 0: raise TimeoutError('Publication checkpoint timed out')
            poll = select.poll(); poll.register(self.peer, select.POLLIN)
            poll.register(self.socket.fileno(), events)
            ready = dict(poll.poll(max(1, math.ceil(left * 1000))))
            if self.peer in ready: raise ChannelError('Owned peer exited during checkpoint')
            flags = ready.get(self.socket.fileno(), 0)
            if flags & (select.POLLERR | select.POLLHUP | select.POLLNVAL):
                raise ChannelError('Publication channel closed')
            if flags & events: return

    @staticmethod
    def deadline(seconds):
        if type(seconds) not in (int, float) or not math.isfinite(seconds) or not 0 < seconds <= 60:
            raise ChannelError('Checkpoint timeout must be bounded')
        return time.monotonic() + seconds

    def send(self, kind, sequence, payload, deadline):
        try:
            self._check()
            if kind not in ('request', 'ack') or type(sequence) is not int or not 0 <= sequence < 64:
                raise ChannelError('Invalid checkpoint frame identity')
            raw = protocol.canonical({'format': FORMAT, 'session': self.session, 'kind': kind, 'sequence': sequence, 'payload': payload})
            if len(raw) > MAX_PACKET: raise ChannelError('Checkpoint packet too large')
            while True:
                self._wait(select.POLLOUT, deadline)
                try: count = self.socket.send(raw, socket.MSG_NOSIGNAL | socket.MSG_DONTWAIT)
                except BlockingIOError: continue
                if count != len(raw): raise ChannelError('Incomplete sequenced-packet send')
                break
        except BaseException:
            self.abort(); raise

    def receive(self, kind, sequence, deadline):
        try:
            while True:
                self._wait(select.POLLIN, deadline)
                try:
                    raw, ancillary, flags, _ = self.socket.recvmsg(MAX_PACKET + 1, socket.CMSG_SPACE(12) + socket.CMSG_SPACE(64 * 4), socket.MSG_DONTWAIT | socket.MSG_CMSG_CLOEXEC)
                except BlockingIOError: continue
                break
            credentials, forbidden = [], False
            # Close imported rights even on malformed/truncated messages. The
            # channel never adopts device, lock, namespace or process handles.
            for level, item, data in ancillary:
                if level == socket.SOL_SOCKET and item == socket.SCM_RIGHTS:
                    rights = array.array('i'); rights.frombytes(data[:len(data) - len(data) % rights.itemsize])
                    for fd in rights: os.close(fd)
                    forbidden = True
                elif level == socket.SOL_SOCKET and item == socket.SCM_CREDENTIALS and len(data) == 12:
                    credentials.append(struct.unpack('3i', data))
                else: forbidden = True
            if forbidden or flags & (socket.MSG_TRUNC | socket.MSG_CTRUNC) or not raw or len(raw) > MAX_PACKET:
                raise ChannelError('Truncated/oversize packet or forbidden ancillary data')
            if len(credentials) != 1 or credentials[0][0] != self.peer_pid or credentials[0][1] != 0:
                raise ChannelError('Message credentials differ from owned peer')
            self._check()
            value = json.loads(raw.decode('ascii'), object_pairs_hook=journal_module.unique_pairs)
            if type(value) is not dict or set(value) != {'format', 'session', 'kind', 'sequence', 'payload'} or value['format'] != FORMAT or value['session'] != self.session or value['kind'] != kind or type(value['sequence']) is not int or value['sequence'] != sequence or protocol.canonical(value) != raw:
                raise ChannelError('Checkpoint frame mismatch or noncanonical encoding')
            return value['payload']
        except BaseException:
            self.abort(); raise


class Client:
    def __init__(self, endpoint, transaction, *, timeout=5):
        if not isinstance(endpoint, Endpoint): raise ChannelError('Owned endpoint required')
        endpoint._check()
        if type(transaction) is not str or not re.fullmatch('[0-9a-f]{32}', transaction):
            raise ChannelError('Expected transaction required')
        Endpoint.deadline(timeout)
        self.endpoint, self.transaction, self.timeout, self.sequence = endpoint, transaction, timeout, 0

    def __call__(self, request):
        try:
            protocol.validate(request)
            if request['transaction'] != self.transaction: raise ChannelError('Client transaction mismatch')
            deadline = Endpoint.deadline(self.timeout)
            self.endpoint.send('request', self.sequence, request, deadline)
            ack = self.endpoint.receive('ack', self.sequence, deadline)
            protocol.validate_ack(request, ack); self.sequence += 1
            return ack
        except BaseException:
            self.endpoint.abort(); raise

    def progress(self, event, evidence):
        try:
            pp = phase_protocol()
            request = {'format': pp.FORMAT, 'transaction': self.transaction, 'event': event, 'evidence': evidence}
            pp.validate(request); deadline = Endpoint.deadline(self.timeout)
            self.endpoint.send('request', self.sequence, request, deadline)
            ack = self.endpoint.receive('ack', self.sequence, deadline)
            pp.validate_ack(request, ack); self.sequence += 1
            return ack
        except BaseException:
            self.endpoint.abort(); raise


class Server:
    """Durably broker one selected stage and optional indexed phase progress.

    The default compatibility mode accepts the isolated initial/stage pair.
    A bound PhaseCoordinator is required for the full prefix and worker-event
    protocol. Neither mode's acknowledgement is native write permission.
    """
    def __init__(self, endpoint, owner, approved, *, timeout=5, phases=None):
        if not isinstance(endpoint, Endpoint) or not isinstance(owner, PublicationOwner):
            raise ChannelError('Owned endpoint and publication owner required')
        endpoint._check()
        self.endpoint, self.owner, self.timeout, self.sequence = endpoint, owner, timeout, 0
        self.phases = phases
        Endpoint.deadline(timeout)
        self.approved = json.loads(protocol.canonical(approved))
        sample = dict(self.approved, stage='.pad2-stage-' + owner.journal.transaction + '-' + '0' * 24 + '.tmp')
        protocol.validate(sample)
        if 'stage' in self.approved or sample['transaction'] != owner.journal.transaction:
            raise ChannelError('Independent selected transaction mismatch')
        if phases is not None:
            if not isinstance(phases, phase_api().PhaseCoordinator) or phases.owner is not owner or phases.approved != self.approved:
                raise ChannelError('Bound indexed phase coordinator required')
            phases.check(); self.previous = self.request = None
            return
        state = owner.check()
        if len(state['records']) not in (1, 2) or state['pending']:
            raise ChannelError('Expected complete initial intent and optional identical stage intent')
        if state['records'][0]['details'].get('publish_selection') != self.approved:
            raise ChannelError('Initial journal intent differs from selected publication')
        self.previous = state['records'][0]['checksum']; self.request = None
        if len(state['records']) == 2:
            record = state['records'][1]
            if record['event'] != 'stage_create_intent': raise ChannelError('Unexpected journal phase')
            self._selection(record['details']); self.request = record['details']

    def _selection(self, request):
        protocol.validate(request)
        if {k: v for k, v in request.items() if k != 'stage'} != self.approved:
            raise ChannelError('Worker request differs from independent selected payload/partition')

    def serve_once(self):
        try:
            deadline = Endpoint.deadline(self.timeout)
            self.owner.check()
            request = self.endpoint.receive('request', self.sequence, deadline)
            progress = type(request) is dict and request.get('format') == 'PAD2-PHASE-CHECKPOINT-1'
            if progress:
                if self.phases is None: raise ChannelError('Worker phase progress requires the full indexed phase policy')
                pp = phase_protocol(); pp.validate(request)
                if request['transaction'] != self.owner.journal.transaction: raise ChannelError('Worker phase transaction differs')
                state = self.phases.check()
                result = self.phases.record(request['event'], request['evidence'], state['journal']['snapshot'])
                ack = pp.acknowledge(request, result)
            else:
                self._selection(request)
                if self.phases is not None:
                    result = self.phases.stage_intent(request)
                else:
                    if self.request is not None and self.request != request:
                        raise ChannelError('Worker changed the owned staging request')
                    result = self.owner.journal.append('stage_create_intent', request, 1, self.previous)
                ack = protocol.acknowledge(request, result)
            if self.phases is not None:
                state = self.phases.check()
                if state['journal']['tail'] != result['record']['checksum']: raise ChannelError('Journal advanced before phase acknowledgement')
            else: self.owner.check()
            self.endpoint.send('ack', self.sequence, ack, deadline)
            if not progress: self.request = json.loads(protocol.canonical(request))
            self.sequence += 1
            return {'ack': ack, 'journal_result': result, 'write_authorized': False}
        except BaseException:
            if self.phases is not None: self.phases.withdraw()
            self.endpoint.abort(); raise

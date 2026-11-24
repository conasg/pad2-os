#!/usr/bin/env python3
"""Indexed journal phase policy; never native device/write permission.

Serialized trusted coordinator only. guard(when,event,details,view) must return
None after independently verifying the native/runtime facts, or raise. The
library validates metadata, not the truth of a synthetic guard's assertions.
"""
import importlib.util
import json
import os
from pathlib import Path


def load(name):
    spec = importlib.util.spec_from_file_location(name.replace('-', '_'), Path(__file__).with_name(name + '.py'))
    module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module); return module


ix, protocol = load('update-index'), load('publish-intent')
FORMAT = 'PAD2-UPDATE-PHASES-1'
WORKER_EVENTS = frozenset(('image_verified', 'image_publish_intent', 'image_published', 'existing_image_verified', 'registry_commit_intent', 'registry_observed'))
CLEANUP = frozenset(('cleanup_intent', 'worker_quiesced', 'restoration_intent', 'cleanup_verified'))
RECOVERY_RESERVE = 16


class PhaseError(ValueError): pass


def exact(value, keys):
    if type(value) is not dict or set(value) != set(keys): raise PhaseError('Phase evidence fields differ')


def mount(value):
    exact(value, ('mount_namespace', 'target'))
    if type(value['mount_namespace']) is not int or not 1 <= value['mount_namespace'] < 1 << 64: raise PhaseError('Owned namespace observation required')
    target(value['target'])


def target(value):
    if type(value) is not str or not value.startswith('/') or value == '/' or value.startswith('//') or len(value.encode()) > 4096 or '\0' in value or str(Path(value)) != value or '..' in Path(value).parts:
        raise PhaseError('Canonical mount target data required')


def validate_prefix(records, intent):
    """Replay already checksum-verified journal records; never device authority."""
    ix.validate_intent(intent)
    if type(records) is not list or not 1 <= len(records) <= ix.jm.MAX_RECORDS: raise PhaseError('Invalid phase record count')
    if records[0]['event'] != 'intent' or records[0]['details'] != intent: raise PhaseError('Initial phase intent differs')
    view = {'phase': 'intent', 'stage': None, 'mount': None, 'registry': None, 'commit_known': False}
    for n, record in enumerate(records):
        if type(record['sequence']) is not int or record['sequence'] != n or record['transaction'] != intent['transaction']:
            raise PhaseError('Phase transaction/sequence differs')
        if n: view = step(view, record['event'], record['details'], intent)
    return view


def step(view, event, details, intent):
    result = json.loads(ix.jm.canonical(view)); phase = view['phase']; selected = intent['publish_selection']
    if phase == 'cleanup_verified': raise PhaseError('Completed cleanup cannot resume publication')
    if event == 'stage_create_intent':
        if phase != 'writable_mount_ready': raise PhaseError('Stage requires verified writable-mount-ready phase')
        protocol.validate(details)
        if {k:v for k,v in details.items() if k != 'stage'} != selected: raise PhaseError('Stage selection differs')
        result['stage'] = details
    elif event == 'cleanup_verified':
        if phase != 'restoration_intent': raise PhaseError('Cleanup result requires quiescence and restoration intent')
        exact(details, ('intent_sha256', 'observation'))
        if details['intent_sha256'] != ix.sha(intent): raise PhaseError('Cleanup intent binding differs')
        observed = ix.observation(details['observation'], intent)
        if view['commit_known'] and observed['publication']['outcome'] != 'committed':
            raise PhaseError('Cleanup cannot deny already known commitment')
        prior = view['registry']
        if prior is not None:
            current = observed['publication']
            if current['outcome'] != 'committed' or current['registry_generation'] < prior['registry_generation']:
                raise PhaseError('Cleanup contradicts observed commitment')
            if current['registry_generation'] == prior['registry_generation'] and current['registry_sha256'] != prior['registry_sha256']:
                raise PhaseError('Cleanup registry checksum differs at equal generation')
    else:
        exact(details, ('boot_id', 'evidence')); ix.valid_uuid(details['boot_id']); e = details['evidence']
        if event not in CLEANUP and details['boot_id'] != intent['boot_id']: raise PhaseError('Publication evidence crossed a boot epoch')
        if event == 'access_enable_intent':
            if phase != 'intent': raise PhaseError('Access enablement out of order')
            exact(e, ('desired_readonly',))
            if e['desired_readonly'] is not False: raise PhaseError('Wrong access intent')
        elif event == 'access_enabled':
            if phase != 'access_enable_intent': raise PhaseError('Missing access intent')
            exact(e, ('partition_readonly',))
            if e['partition_readonly'] is not False: raise PhaseError('Writable partition not observed')
        elif event == 'writable_mount_intent':
            if phase != 'access_enabled': raise PhaseError('Mount attempted before access observation')
            mount(e); result['mount'] = e
        elif event == 'writable_mount_ready':
            if phase != 'writable_mount_intent': raise PhaseError('Missing writable mount intent')
            exact(e, ('mount_namespace', 'target', 'writable', 'enrollment_sha256'))
            mount({k:e[k] for k in ('mount_namespace','target')})
            if {k:e[k] for k in ('mount_namespace','target')} != view['mount'] or e['writable'] is not True or e['enrollment_sha256'] != intent['enrollment_sha256']:
                raise PhaseError('Owned writable mount observation differs')
        elif event == 'image_verified':
            if phase != 'stage_create_intent': raise PhaseError('No owned stage for file verification')
            exact(e, ('image_sha256','image_bytes','file_flushed'))
            if e['image_sha256'] != selected['image_sha256'] or type(e['image_bytes']) is not int or e['image_bytes'] != selected['image_bytes'] or e['file_flushed'] is not True: raise PhaseError('Stage file barrier/bytes differ')
        elif event == 'image_publish_intent':
            if phase != 'image_verified': raise PhaseError('Unverified stage cannot be published')
            exact(e, ('stage','target','image_sha256'))
            if e != {k:view['stage'][k] for k in ('stage','target','image_sha256')}: raise PhaseError('Publication intent differs from owned stage')
        elif event in ('image_published', 'existing_image_verified'):
            if phase != ('image_publish_intent' if event == 'image_published' else 'writable_mount_ready'): raise PhaseError('Image observation out of order')
            exact(e, ('target','image_sha256','image_bytes','directory_flushed'))
            if any(e[k] != selected[k] for k in ('target','image_sha256','image_bytes')) or type(e['image_bytes']) is not int or e['directory_flushed'] is not True: raise PhaseError('Durable immutable image differs')
        elif event == 'registry_commit_intent':
            if phase not in ('image_published','existing_image_verified'): raise PhaseError('Registry cannot reference an unflushed image')
            exact(e, ('target','image_sha256','old_registry'))
            exact(e['old_registry'], ('generation','sha256')); ix.generation(e['old_registry']['generation']); ix.digest(e['old_registry']['sha256'])
            if e['target'] != selected['target'] or e['image_sha256'] != selected['image_sha256'] or e['old_registry'] != intent['old_registry']: raise PhaseError('Registry commit intent differs')
        elif event == 'registry_observed':
            if phase != 'registry_commit_intent': raise PhaseError('Missing registry commit intent')
            exact(e, ('registry_generation','registry_sha256','image_sha256'))
            ix.generation(e['registry_generation']); ix.digest(e['registry_sha256'])
            if e['image_sha256'] != selected['image_sha256'] or e['registry_generation'] < intent['old_registry']['generation']: raise PhaseError('Registry observation differs')
            if e['registry_generation'] == intent['old_registry']['generation'] and e['registry_sha256'] != intent['old_registry']['sha256']: raise PhaseError('Equal generation checksum changed')
            result['registry'] = e
            result['commit_known'] = True
        elif event == 'cleanup_intent':
            exact(e, ('reason','publication'))
            if e['reason'] not in ('normal','operation_failed','recovery') or e['publication'] not in ('unknown','committed','not_committed'): raise PhaseError('Invalid cleanup classification')
            if e['reason'] == 'normal' and phase != 'registry_observed': raise PhaseError('Normal completion requires independent registry observation')
            if view['commit_known'] and e['publication'] == 'not_committed': raise PhaseError('Cleanup cannot deny an observed commit')
            if e['publication'] == 'committed': result['commit_known'] = True
        elif event == 'worker_quiesced':
            if phase != 'cleanup_intent': raise PhaseError('Missing cleanup intent')
            exact(e, ('worker_tree_reaped','namespace_handles_closed','writable_mount_absent','exclusive_partition_claim'))
            if any(v is not True for v in e.values()): raise PhaseError('Worker/mount/claim quiescence unverified')
        elif event == 'restoration_intent':
            if phase != 'worker_quiesced': raise PhaseError('Restoration requires verified worker quiescence')
            exact(e, ('target',)); target(e['target'])
        else: raise PhaseError('Unknown update phase event')
    result['phase'] = event
    return result


class PhaseCoordinator:
    def __init__(self, owner, index, guard, *, recovery_only=False):
        if not callable(guard) or type(recovery_only) is not bool: raise PhaseError('Trusted runtime guard and explicit role required')
        self.owner, self.index, self.guard = owner, index, guard
        self.recovery_only = recovery_only or getattr(owner, '_pad2_phase_recovery_only', False)
        if self.recovery_only: owner._pad2_phase_recovery_only = True
        if index.lease is not owner.lease: raise PhaseError('Index and journal must share the held lease')
        active = index.inspect()['active']
        if active is None: raise PhaseError('No armed active transaction')
        self.active_checksum = active['checksum']; self.intent = json.loads(ix.jm.canonical(active['intent']))
        self.approved = self.intent['publish_selection']; self.check()

    def check(self):
        if getattr(self.owner, '_pad2_phase_recovery_only', False): self.recovery_only = True
        journal, index = self.owner.check(), self.index.inspect()
        if index['active'] is None or index['active']['checksum'] != self.active_checksum or index['pending'] or journal['pending']:
            raise PhaseError('Active/index/journal binding changed or has pending records')
        if self.owner.journal.device != self.index.device or self.owner.journal.transaction != self.intent['transaction']: raise PhaseError('Journal filesystem/transaction binding differs')
        if not index['same_boot'] and not self.recovery_only: raise PhaseError('New boot permits recovery only')
        if not self.recovery_only and not self.index.armed_in_this_session(self.active_checksum):
            raise PhaseError('Reopened index permits recovery only, even in the same boot')
        view = validate_prefix(journal['records'], self.intent)
        receipt = index['completed'].get(self.intent['transaction'])
        if receipt is not None and (view['phase'] != 'cleanup_verified' or receipt['journal_tail'] != journal['tail']):
            raise PhaseError('Completion receipt appeared before matching terminal cleanup')
        return {'journal': journal, 'index': index, 'view': view, 'write_authorized': False}

    def withdraw(self):
        self.recovery_only = True
        self.owner._pad2_phase_recovery_only = True
        self.index.withdraw_publication()

    def _guard(self, when, event, details, state):
        before = ix.sha(details)
        journal_snapshot, index_snapshot = state['journal']['snapshot'], state['index']['snapshot']
        if self.guard(when, event, json.loads(ix.jm.canonical(details)), json.loads(ix.jm.canonical(state))) is not None:
            raise PhaseError('Runtime guard must raise on refusal and return None only on success')
        fresh = self.check()
        if ix.sha(details) != before or fresh['journal']['snapshot'] != journal_snapshot or fresh['index']['snapshot'] != index_snapshot:
            raise PhaseError('State changed while runtime guard was running')

    def record(self, event, evidence, expected_snapshot):
        try:
            state = self.check()
            if state['journal']['snapshot'] != expected_snapshot: raise PhaseError('Phase journal CAS differs')
            if self.recovery_only and event not in CLEANUP: raise PhaseError('Recovery owner cannot resume publication')
            if event == 'stage_create_intent': details = json.loads(ix.jm.canonical(evidence))
            elif event == 'cleanup_verified':
                details = json.loads(ix.jm.canonical(evidence))
                if details.get('observation', {}).get('boot_id') != ix.boot_id(): raise PhaseError('New cleanup record needs current-boot observation')
            else: details = {'boot_id': ix.boot_id(), 'evidence': json.loads(ix.jm.canonical(evidence))}
            records = state['journal']['records']; last = records[-1]
            replay = last['event'] == event and last['details'] == details
            if replay:
                if event == 'stage_create_intent' and state['view']['phase'] != 'stage_create_intent': raise PhaseError('Late stage replay')
                sequence, previous = len(records)-1, last['previous']
            else:
                step(state['view'], event, details, self.intent)
                if event not in CLEANUP and len(records) >= ix.jm.MAX_RECORDS-RECOVERY_RESERVE: raise PhaseError('Journal recovery reserve reached')
                sequence, previous = len(records), state['journal']['tail']
            self._guard('before', event, details, state)
            result = self.owner.journal.append(event, details, sequence, previous)
            if event == 'cleanup_intent': self.withdraw()
            after = self.check()
            if after['view']['phase'] != event: raise PhaseError('Phase advanced before acknowledgement')
            self._guard('after', event, details, after)
            return result
        except BaseException:
            self.withdraw()
            raise

    def stage_intent(self, request):
        try:
            state = self.check()
            if state['view']['phase'] not in ('writable_mount_ready','stage_create_intent'): raise PhaseError('Stage acknowledgement no longer permitted')
            if state['view']['stage'] is not None and state['view']['stage'] != request: raise PhaseError('Owned stage request changed')
            return self.record('stage_create_intent', request, state['journal']['snapshot'])
        except BaseException:
            self.withdraw()
            raise

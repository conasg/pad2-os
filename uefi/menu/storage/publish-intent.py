#!/usr/bin/env python3
"""Bounded pre-create intent/acknowledgement data; never device authority."""
import hashlib
import json
import re
import uuid

FORMAT = 'PAD2-PUBLISH-INTENT-1'
ACK_FORMAT = 'PAD2-PUBLISH-INTENT-ACK-1'
MAX_RECORDS = 64


def canonical(value):
    return json.dumps(value, sort_keys=True, separators=(',', ':'), ensure_ascii=True, allow_nan=False).encode('ascii')


def token(value, pattern):
    return type(value) is str and re.fullmatch(pattern, value) is not None


def validate(value):
    keys = {'format', 'event', 'transaction', 'stage', 'target', 'image_sha256',
            'image_bytes', 'installation', 'release', 'identity'}
    if type(value) is not dict or set(value) != keys or value['format'] != FORMAT or value['event'] != 'stage_create':
        raise ValueError('Invalid publication intent envelope')
    if not token(value['transaction'], '[0-9a-f]{32}') or not token(value['image_sha256'], '[0-9a-f]{64}'):
        raise ValueError('Expected transaction and image identities')
    if not token(value['installation'], '[a-z0-9][a-z0-9-]{0,31}') or not token(value['release'], '[A-Za-z0-9][A-Za-z0-9._+-]{0,79}'):
        raise ValueError('Invalid installation/release')
    target = value['installation'] + '-' + value['release'] + '-' + value['image_sha256'][:16] + '.efi'
    if value['target'] != target or not token(value['stage'], r'\.pad2-stage-' + value['transaction'] + r'-[0-9a-f]{24}\.tmp'):
        raise ValueError('Staging and destination must be owned basenames')
    if type(value['image_bytes']) is not int or not 64 <= value['image_bytes'] <= 256 * 1024 * 1024:
        raise ValueError('Invalid image extent')
    identity = value['identity']
    if type(identity) is not dict or set(identity) != {'partition', 'start', 'size', 'guid'}:
        raise ValueError('Invalid partition identity data')
    if any(type(identity[k]) is not int or not 1 <= identity[k] <= (1 << 64) - 1 for k in ['partition', 'start', 'size']):
        raise ValueError('Invalid partition identity numbers')
    if identity['start'] + identity['size'] > (1 << 64) - 1 or type(identity['guid']) is not str or str(uuid.UUID(identity['guid'])) != identity['guid']:
        raise ValueError('Invalid partition extent/GUID')
    if len(canonical(value)) > 4096:
        raise ValueError('Publication intent exceeds bound')
    return value


def digest(value):
    return hashlib.sha256(canonical(validate(value))).hexdigest()


def acknowledge(value, journal_result):
    """Encode an ack only from the matching returned journal append result.

    The coordinator must trust/bind that journal and channel separately. This
    function does not prove the filesystem, hardware or helper is trustworthy.
    """
    expected = digest(value)
    if type(journal_result) is not dict or journal_result.get('durable') is not True:
        raise ValueError('Journal did not acknowledge its flush barrier')
    record = journal_result.get('record')
    if type(record) is not dict or record.get('transaction') != value['transaction'] or record.get('event') != 'stage_create_intent' or record.get('details') != value:
        raise ValueError('Journal acknowledgement does not bind this intent')
    keys = {'format', 'transaction', 'sequence', 'previous', 'event', 'details', 'checksum'}
    if set(record) != keys or record['format'] != 'PAD2-UPDATE-JOURNAL-1' or record['checksum'] != hashlib.sha256(canonical({k: v for k, v in record.items() if k != 'checksum'})).hexdigest():
        raise ValueError('Returned journal record integrity differs')
    ack = {'format': ACK_FORMAT, 'transaction': value['transaction'], 'intent_sha256': expected,
           'journal_sequence': record.get('sequence'), 'journal_record_sha256': record.get('checksum'), 'durable': True}
    validate_ack(value, ack)
    return ack


def validate_ack(value, ack):
    expected = digest(value)
    keys = {'format', 'transaction', 'intent_sha256', 'journal_sequence', 'journal_record_sha256', 'durable'}
    if type(ack) is not dict or set(ack) != keys or ack['format'] != ACK_FORMAT or ack['transaction'] != value['transaction'] or ack['intent_sha256'] != expected or ack['durable'] is not True:
        raise ValueError('Missing or mismatched durable publication acknowledgement')
    if type(ack['journal_sequence']) is not int or not 0 <= ack['journal_sequence'] < MAX_RECORDS or not token(ack['journal_record_sha256'], '[0-9a-f]{64}'):
        raise ValueError('Invalid journal acknowledgement identity')
    return ack

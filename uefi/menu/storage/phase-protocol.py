#!/usr/bin/env python3
"""Bounded worker phase request/ack data, not native permission."""
import hashlib
import importlib.util
import re
import uuid
from pathlib import Path


def load(name):
    spec = importlib.util.spec_from_file_location(name.replace('-', '_'), Path(__file__).with_name(name+'.py'))
    result=importlib.util.module_from_spec(spec);spec.loader.exec_module(result);return result


jm=load('update-journal')
FORMAT='PAD2-PHASE-CHECKPOINT-1'
ACK='PAD2-PHASE-CHECKPOINT-ACK-1'
EVENTS=frozenset(('image_verified','image_publish_intent','image_published','existing_image_verified','registry_commit_intent','registry_observed'))


def validate(value):
    if type(value) is not dict or set(value)!={'format','transaction','event','evidence'} or value['format']!=FORMAT or value['event'] not in EVENTS or type(value['evidence']) is not dict:
        raise ValueError('Invalid worker phase checkpoint')
    if type(value['transaction']) is not str or not re.fullmatch('[0-9a-f]{32}',value['transaction']):raise ValueError('Invalid transaction')
    jm.bounded(value)
    if len(jm.canonical(value))>4096:raise ValueError('Phase request exceeds bound')
    return value


def digest(value):return hashlib.sha256(jm.canonical(validate(value))).hexdigest()


def acknowledge(value,result):
    digest(value)
    if type(result) is not dict or result.get('durable') is not True:raise ValueError('Phase record not durable')
    record=result.get('record')
    if type(record) is not dict or type(record.get('details')) is not dict or record.get('transaction')!=value['transaction'] or record.get('event')!=value['event'] or record['details'].get('evidence')!=value['evidence']:
        raise ValueError('Phase acknowledgement record differs')
    if set(record)!={'format','transaction','sequence','previous','event','details','checksum'} or set(record['details'])!={'boot_id','evidence'}:
        raise ValueError('Phase record envelope differs')
    boot=record['details']['boot_id']
    if type(boot) is not str or str(uuid.UUID(boot))!=boot:raise ValueError('Invalid phase boot identity')
    body={k:v for k,v in record.items() if k!='checksum'}
    if record.get('format')!=jm.FORMAT or record.get('checksum')!=hashlib.sha256(jm.canonical(body)).hexdigest():raise ValueError('Phase record checksum differs')
    ack={'format':ACK,'transaction':value['transaction'],'request_sha256':digest(value),'journal_sequence':record['sequence'],'journal_record_sha256':record['checksum'],'durable':True}
    return validate_ack(value,ack)


def validate_ack(value,ack):
    if type(ack) is not dict or set(ack)!={'format','transaction','request_sha256','journal_sequence','journal_record_sha256','durable'} or ack['format']!=ACK or ack['transaction']!=value['transaction'] or ack['request_sha256']!=digest(value) or ack['durable'] is not True:
        raise ValueError('Phase acknowledgement mismatch')
    if type(ack['journal_sequence']) is not int or not 0<=ack['journal_sequence']<jm.MAX_RECORDS or type(ack['journal_record_sha256']) is not str or not re.fullmatch('[0-9a-f]{64}',ack['journal_record_sha256']):raise ValueError('Invalid phase journal identity')
    return ack

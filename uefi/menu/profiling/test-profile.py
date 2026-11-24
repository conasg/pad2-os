#!/usr/bin/env python3
"""Validate the C-produced synthetic fixture and adversarial wire mutations."""
import importlib.util
from pathlib import Path
import struct
import sys

spec = importlib.util.spec_from_file_location('profile_reader', Path(__file__).with_name('read-profile.py'))
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
data = Path(sys.argv[1]).read_bytes()
r = m.decode(data)
assert r['milliseconds']['shimToMenuReady'] == 8.5
assert r['milliseconds']['menuPreparationAndFirstDraw'] == 1
assert r['milliseconds']['buttonInitializationAfterFirstDraw'] == .5
assert r['milliseconds']['dispatcherTraceRendering'] == .4
assert r['records'][0]['guid'] == '12345678-9abc-def0-0102-030405060708'
assert r['records'][1]['status'] == '0x800000000000000e'
assert r['records'][2]['completeAtMenu'] is False
assert r['records'][2]['executionMs'] == 1.8
assert r['slowestCompletedOperations'][0]['executionMs'] == 4.3

def header_change(field, value):
    h = list(m.HEADER.unpack_from(data))
    h[m.FIELDS.index(field)] = value
    return m.HEADER.pack(*h) + data[m.HEADER.size:]

def record_change(index, field, value):
    fields = ['guid','phase','closed','begin','end','before','after','status']
    offset = m.HEADER.size + m.RECORD.size*index
    values = list(m.RECORD.unpack_from(data, offset))
    values[fields.index(field)] = value
    return data[:offset] + m.RECORD.pack(*values) + data[offset+m.RECORD.size:]

bad = [data[:10],data[:-1],data+b'\x00',
       header_change('signature',0),header_change('version',2),
       header_change('capacity',1000),header_change('count',257),
       header_change('frequency',0),header_change('menuEntry',99999),
       header_change('traceTicks',1),header_change('traceTicks',99999),
       header_change('traceCalls',0),header_change('traceTicks',401),
       record_change(0,'phase',0xff),record_change(0,'closed',2),
       record_change(0,'begin',0),record_change(0,'end',2100),
       record_change(0,'before',9999),record_change(1,'end',99999),
       record_change(2,'status',1),record_change(2,'end',9000)]
for malformed in bad:
    try:
        m.decode(malformed)
    except ValueError:
        pass
    else:
        raise AssertionError('accepted malformed profile')
for field in ['dropped','invalidPairs']:
    assert not m.decode(header_change(field,1))['recordingComplete']
print(f'profile decoder: C fixture and {len(bad)} malformed inputs passed; incomplete recording flagged')

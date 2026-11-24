#!/usr/bin/env python3
"""Decode a captured caihong,uefi-profile-v1 DT property. Reads one local file.

On the tablet's Linux, supply the property below /sys/firmware/devicetree/base/
chosen/. This tool never connects to a device. Values exclude time before entry
into our BootShim, and are not valid native-boot or power-on elapsed times.
"""
import argparse
import json
from pathlib import Path
import struct
import uuid

HEADER = struct.Struct('<Q4I10Q')
RECORD = struct.Struct('<16sII5Q')
SIGNATURE = int.from_bytes(b'PD2PROF1', 'little')
FIELDS = ['signature', 'version', 'capacity', 'count', 'dropped', 'frequency',
          'firstDispatch', 'menuEntry', 'menuVisible', 'menuReady', 'shimEntry',
          'secEntry', 'traceTicks', 'traceCalls', 'invalidPairs']


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError('truncated timing header')
    h = dict(zip(FIELDS, HEADER.unpack_from(data)))
    if h['signature'] != SIGNATURE or h['version'] != 1 or h['capacity'] != 256:
        raise ValueError('unsupported timing format')
    if h['count'] > h['capacity'] or len(data) != HEADER.size + h['count'] * RECORD.size:
        raise ValueError('timing record count/size mismatch')
    if not 1000000 <= h['frequency'] <= 2000000000:
        raise ValueError('implausible counter frequency')
    timeline = [h[k] for k in ['shimEntry', 'secEntry', 'firstDispatch', 'menuEntry', 'menuVisible', 'menuReady']]
    if timeline != sorted(timeline):
        raise ValueError('counter discontinuity or invalid phase ordering')
    ms = lambda ticks: round(ticks * 1000 / h['frequency'], 3)
    trace_sum = 0
    rows = []
    for i in range(h['count']):
        guid, phase, closed, begin, end, before, after, status = RECORD.unpack_from(data, HEADER.size + i * RECORD.size)
        menu_step = phase in (0x50, 0x52, 0x54)  # Pad2ProfileBds.h: recorded by the menu itself
        if phase not in (0x40, 0x42, 0x44, 0x50, 0x52, 0x54) or closed not in (0, 1):
            raise ValueError('invalid record phase/flags')
        if menu_step:
            if begin < h['menuEntry'] or (closed and end < begin):
                raise ValueError('menu step outside measured interval')
            rows.append({'guid': str(uuid.UUID(bytes_le=guid)),
                         'operation': {0x50: 'menu: storage start', 0x52: 'menu: saved entries',
                                       0x54: 'menu: Linux files read and checked (after the choice)'}[phase],
                         'completeAtMenu': bool(closed), 'menuStep': True,
                         'executionMs': ms(end - begin) if closed else None, 'traceMs': 0, 'status': None})
            continue
        if not h['firstDispatch'] <= begin <= h['menuReady']:
            raise ValueError('record begins outside measured interval')
        if closed and not begin <= end <= h['menuReady']:
            raise ValueError('record ends outside measured interval')
        if not closed and (end or after or status):
            raise ValueError('open record has completion data')
        if before > begin - h['firstDispatch'] or after > h['menuReady'] - end:
            raise ValueError('trace duration outside measured interval')
        trace_sum += before + after
        rows.append({'guid': str(uuid.UUID(bytes_le=guid)),
                     'operation': {0x40: 'load', 0x42: 'start', 0x44: 'firmware-volume'}[phase],
                     'completeAtMenu': bool(closed),
                     'executionMs': ms((end if closed else h['menuReady']) - begin),
                     'traceMs': ms(before + after), 'status': hex(status) if closed else None})
    if trace_sum > h['traceTicks'] or h['traceTicks'] > h['menuReady'] - h['firstDispatch']:
        raise ValueError('inconsistent total trace duration')
    if not h['dropped'] and not h['invalidPairs']:
        if trace_sum != h['traceTicks'] or sum(1 + int(r['completeAtMenu']) for r in rows if not r.get('menuStep')) != h['traceCalls']:
            raise ValueError('trace accounting mismatch')
    return {
        'scope': 'UEFI BootShim entry to menu ready; excludes native loading and user countdown/selection',
        'frequencyHz': h['frequency'],
        'milliseconds': {
            'shimToSec': ms(h['secEntry'] - h['shimEntry']),
            'secToFirstDispatch': ms(h['firstDispatch'] - h['secEntry']),
            'firstDispatchToMenuEntry': ms(h['menuEntry'] - h['firstDispatch']),
            'menuPreparationAndFirstDraw': ms(h['menuVisible'] - h['menuEntry']),
            'buttonInitializationAfterFirstDraw': ms(h['menuReady'] - h['menuVisible']),
            'shimToFirstMenuDraw': ms(h['menuVisible'] - h['shimEntry']),
            'shimToMenuReady': ms(h['menuReady'] - h['shimEntry']),
            'dispatcherTraceRendering': ms(h['traceTicks']),
        },
        'recordingComplete': h['dropped'] == 0 and h['invalidPairs'] == 0,
        'droppedRecords': h['dropped'], 'invalidPairs': h['invalidPairs'],
        'traceCalls': h['traceCalls'],
        'records': rows,
        'menuSteps': [r for r in rows if r.get('menuStep')],
        'slowestCompletedOperations': sorted([r for r in rows if r['completeAtMenu'] and not r.get('menuStep')],
                                            key=lambda r: r['executionMs'], reverse=True)[:10],
        'note': 'First draw means framebuffer drawing/cache maintenance completed, not measured panel scanout. Ready means button mapping initialized. An open BDS start includes menu preparation; do not sum it with nested work.',
    }


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('input', type=Path)
    args = p.parse_args()
    try:
        result = decode(args.input.read_bytes())
    except (ValueError, OSError) as error:
        p.error(str(error))
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()

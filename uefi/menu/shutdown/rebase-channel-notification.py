#!/usr/bin/env python3
"""Reapply only the pinned r8 native channel-wait changes to a checked RX gate.

Offline binary composition, never a device or firmware-partition operation.
The exact input pins are deliberate: a new adapter needs its own replay first.
"""
import argparse
import hashlib
import json
import struct
from pathlib import Path

NOTIFY = 'e06082e5e0c5de7b68a8805067f297c1412d9691abe1e7a1f6fdbddf78f9d978'
SUBMIT_NOTIFY = '2ec49c9a98f5075e3f1542ece8338dd6c79fd157f4208a796cd3a4c0b15396eb'
OLD_NOTIFY = '6b7db3208834fe5ab4dba1bce520fa84879775f45f83826f8deddc8aa07e60ed'
CHANNEL = '68aad4be7def5879218086cb0894a27cedeafacbeb45f644ae7ece9fb446a79f'
ORIGINAL = '5b398538d48b9db4465b7b4d8198a6e16a47d46040aef5a034eed249c84c4bd2'
SITES = {0x22c4, 0x2344, 0x23c0, 0x23c8, 0x23d8,
         0x2460, 0x25a0, 0x262c, 0x2634, 0x234c, 0x25a8}


def digest(b):
    return hashlib.sha256(b).hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--notification-dir', type=Path, required=True)
    p.add_argument('--old-notification', type=Path, required=True)
    p.add_argument('--old-channel', type=Path, required=True)
    p.add_argument('--output-dir', type=Path, required=True)
    a = p.parse_args()
    before = a.old_notification.read_bytes()
    channel = a.old_channel.read_bytes()
    b = bytearray((a.notification_dir / 'PmicGlinkDxe.shutdown-test.efi').read_bytes())
    m = json.loads((a.notification_dir / 'manifest.json').read_text())
    assert digest(before) == OLD_NOTIFY and digest(channel) == CHANNEL
    selected=digest(b)
    assert selected in (NOTIFY,SUBMIT_NOTIFY) and selected==m['outputSHA256'] and m['inputSHA256'] == ORIGINAL
    assert len(b) == len(before) == len(channel) == 0xe000
    differences = {i for i in range(0, len(before), 4) if before[i:i+4] != channel[i:i+4]}
    assert differences == SITES, 'historical channel delta changed'
    # The revised adapter may change only its two branches and appended section.
    exceptions = set(range(0x4430, 0x4434)) | set(range(0x26b0, 0x26b4))
    assert all(x == y or i in exceptions for i, (x, y) in enumerate(zip(before[:0xd000], b[:0xd000])))
    for rva, symbol in ((0x4430, 'shutdown_notify'), (0x26b0, 'observe_rx')):
        delta = m['symbols'][symbol] - rva
        assert delta % 4 == 0 and -(1 << 27) <= delta < (1 << 27)
        assert struct.unpack_from('<I', b, rva)[0] == 0x14000000 | ((delta // 4) & 0x3ffffff)
    changes = []
    for rva in sorted(SITES):
        assert b[rva:rva+4] == before[rva:rva+4]
        b[rva:rva+4] = channel[rva:rva+4]
        changes.append({'rva': hex(rva), 'before': before[rva:rva+4].hex(),
                        'after': channel[rva:rva+4].hex(), 'purpose': 'unchanged r8 channel-wait guard'})
    assert b[0xd000:] == (a.notification_dir / 'PmicGlinkDxe.shutdown-test.efi').read_bytes()[0xd000:]
    m['notificationInputSHA256'] = selected
    m['channelReferenceSHA256'] = CHANNEL
    m['outputSHA256'] = digest(b)
    m['changes'] += changes
    m['channelInitBounds'] = {'linkPolls': 1000, 'openPolls': 1000, 'notHardwareQualified': True}
    m['compositionSourceSHA256'] = digest(Path(__file__).read_bytes())
    a.output_dir.mkdir(parents=True, exist_ok=False)
    (a.output_dir / 'PmicGlinkDxe.shutdown-test.efi').write_bytes(b)
    (a.output_dir / 'manifest.json').write_text(json.dumps(m, indent=2) + '\n')
    print(json.dumps(m, indent=2))


if __name__ == '__main__':
    main()

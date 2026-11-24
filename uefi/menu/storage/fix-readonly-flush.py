#!/usr/bin/env python3
"""Offline derivative: no-op FlushBlocks for the exact write-denying driver.

Never apply this to a writable driver: it would lose flush guarantees.
All write/erase/secure-interface restrictions remain byte-identical.
"""
import argparse
import hashlib
import json
from pathlib import Path

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--source', type=Path, required=True)
p.add_argument('--output', type=Path, required=True)
a = p.parse_args()
b = bytearray((a.source / 'UFSDxe.discovery-only.efi').read_bytes())
assert hashlib.sha256(b).hexdigest() == '6d22680fbd1e3138547a973297e0f458f9d06a8d6b37d69371c2de70bcbb2f0a'
assert b[0x1664:0x166c].hex() == 'fd7bbea9f44f01a9'
# MOV X0, XZR; RET. No protocol callback, device request, or memory access.
b[0x1664:0x166c] = bytes.fromhex('e0031faac0035fd6')
a.output.mkdir(parents=True, exist_ok=False)
(a.output / 'UFSDxe.discovery-only.efi').write_bytes(b)
m = json.loads((a.source / 'manifest.json').read_text())
m['parentSHA256'] = m['outputSHA256']
m['outputSHA256'] = hashlib.sha256(b).hexdigest()
m['readOnlyNoopFlush'] = True
m['changes'].append({'rva': '0x1664', 'before': 'fd7bbea9f44f01a9',
                    'after': 'e0031faac0035fd6',
                    'reason': 'Synchronous read-only driver has no accepted writes to flush'})
m['scope'] = 'Offline read-only FlushBlocks correction; requires new hardware qualification'
(a.output / 'manifest.json').write_text(json.dumps(m, indent=2) + '\n')
print(m['outputSHA256'])

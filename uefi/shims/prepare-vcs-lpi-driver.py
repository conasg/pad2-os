#!/usr/bin/env python3
"""Offline research component only. Never replace the normal DXE VCS stub."""
import argparse, hashlib, json, struct
from pathlib import Path

ORIGINAL = '4caf403f422460b4857265d016e6aa44dbbf0c1d491b92be834380f77866464e'

def restrict(image, fail_closed=False):
    if hashlib.sha256(image).hexdigest() != ORIGINAL:
        raise ValueError('Unrecognized original VCS binary')
    b = bytearray(image)
    assert struct.unpack_from('<QI', b, 0x7be0) == (0x9250, 9)
    for offset, name in [(0x97a0, b'/vcs/vdd_lpi_mx'), (0x98b0, b'/vcs/vdd_lpi_cx')]:
        for field in (40, 104):
            pointer = struct.unpack_from('<Q', b, offset + field)[0]
            assert b[pointer:pointer + len(name) + 1] == name + b'\0'
    # Existing DIR64 relocation for this pointer is preserved.
    struct.pack_into('<QI', b, 0x7be0, 0x97a0, 2)
    assert all(i in range(0x7be0, 0x7bec) for i, (x, y) in enumerate(zip(image, b)) if x != y)
    if fail_closed:
        def word(at, expected, value):
            assert struct.unpack_from('<I', b, at)[0] == expected
            struct.pack_into('<I', b, at, value)
        # Return config/rail initialization failures instead of logging and continuing.
        for at, target in [(0x1954, 0x196c), (0x1984, 0x199c)]:
            word(at, 0x34000000 | (((target-at)//4)<<5),
                 0x35000000 | (((0x19ec-at)//4)<<5))
            old = struct.unpack_from('<I', image, at+4)[0]
            word(at+4, old, 0x14000000 | ((target-at-4)//4))
        # Single caller of6978 is init475c. Preserve EFI status, NOT request id.
        word(0x69e0, 0x2a1f03e0, 0x12800000) # missing RPMh => -1
        word(0x6a0c, 0xb9401fa0, 0xd503201f) # keep slot19 status in X0
        word(0x4804, 0x2a1f03e0, 0xd503201f) # propagate to init loop
    return bytes(b)

if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--original', type=Path, required=True)
    p.add_argument('--output-dir', type=Path, required=True)
    p.add_argument('--fail-closed', action='store_true')
    a = p.parse_args()
    image = restrict(a.original.read_bytes(), a.fail_closed)
    a.output_dir.mkdir(parents=True, exist_ok=False)
    (a.output_dir / 'VcsDxe.lpi-research.efi').write_bytes(image)
    (a.output_dir / 'manifest.json').write_text(json.dumps({
        'status': 'OFFLINE COMPONENT ONLY; not integrated or qualified for tablet',
        'originalSHA256': ORIGINAL,
        'sha256': hashlib.sha256(image).hexdigest(),
        'changes': {'0x7be0': 'rail table 0x9250 -> 0x97a0', '0x7be8': 'rail count 9 -> 2'},
        'codeChanged': a.fail_closed,
        'failurePropagation': a.fail_closed,
        'normalDxeStubMustRemain': True,
        'scope': 'Native LPI MX/CX rails and their SSC aliases only; init issues RPMh calls. Not read-only.',
        'limits': 'Deferred-loading integration, constructor dependencies, NPA registration completion, RPMh behavior and hardware safety remain to qualify.'
    }, indent=2) + '\n')

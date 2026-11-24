#!/usr/bin/env python3
import importlib.util
import json
import hashlib
import tempfile
from pathlib import Path

spec = importlib.util.spec_from_file_location('repair', Path(__file__).with_name('prepare-recovery-repair.py'))
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)


def rejected(f):
    try:
        f()
    except (ValueError, FileExistsError):
        return
    raise AssertionError('unsafe input accepted')


def main():
    root = Path(__file__).resolve().parents[3]/'build/uefi-next-20261114/android-recovery-repeat-20261115'
    original = (root/'misc-first4096-before.bin').read_bytes()
    command_only = (root/'misc-first4096-after.bin').read_bytes()
    a, changed = m.repair_bytes(original)
    b, changed_again = m.repair_bytes(command_only)
    assert changed and changed_again and a == b
    assert m.repair_bytes(a) == (a, False)
    assert a[:32] == bytes(32) and a[64:832] == bytes(768)
    assert a[32:64] == original[32:64] and a[832:] == original[832:]
    # Rehearse the precise combined-prefix replacement in a full misc-sized file.
    tail = bytes(range(256))*4080
    assert len(tail) == 1048576-4096
    for prefix in (original, command_only):
        whole = prefix+tail
        repaired = m.repair_bytes(whole[:4096])[0]+whole[4096:]
        assert repaired[4096:] == tail and len(repaired) == 1048576
        assert all(i < 32 or 64 <= i < 832 for i, (x, y) in enumerate(zip(whole, repaired)) if x != y)
    for length in (0, 2048, 4095, 4097, 1048576):
        rejected(lambda: m.repair_bytes(bytes(length)))
    for offset in (0, 13, 31, 32, 64, 84, 832, 2048, 4095):
        x = bytearray(original);x[offset] ^= 1
        rejected(lambda: m.repair_bytes(bytes(x)))
    with tempfile.TemporaryDirectory() as d:
        source = Path(d)/'saved';source.write_bytes(command_only)
        output = Path(d)/'bundle'
        report = m.prepare(source, output)
        assert source.read_bytes() == command_only
        assert (output/'after.bin').read_bytes() == a
        assert (output/'before.bin').read_bytes() == command_only
        manifest = (output/'manifest.json').read_bytes()
        assert (output/'COMPLETE').read_text().strip() == hashlib.sha256(manifest).hexdigest()
        assert json.loads(manifest) == report
        rejected(lambda: m.prepare(source, output))
        link = Path(d)/'symlink';link.symlink_to(source)
        rejected(lambda: m.prepare(link, Path(d)/'bad'))
        source.write_bytes(bytes(2048))
        rejected(lambda: m.prepare(source, Path(d)/'short'))
    print('PASS: both recorded preimages, idempotence, combined prefix, full 1MiB tail preservation, changed-request refusals and immutable bundle commit')


if __name__ == '__main__':
    main()

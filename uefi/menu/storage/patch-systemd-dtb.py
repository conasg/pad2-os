#!/usr/bin/env python3
"""Prepare a narrow fail-closed DTB change to reviewed systemd 257.13 source.

Writes a NEW source file and audit report; does not build, install or modify
the input. A changed binary must pass actual-stub VM negatives before use.
"""
import argparse
import difflib
import hashlib
import json
from pathlib import Path

PIN = '6441770acff4a3b982c34927fa634244385b1c0433cb84880a7109e0ac1d1f19'


def patch(source):
    if hashlib.sha256(source).hexdigest() != PIN:
        raise ValueError('Unreviewed packaged systemd stub.c')
    text = source.decode()
    start = text.index('static void install_embedded_devicetree(')
    end = text.index('\nstatic void load_all_addons(', start)
    original = text[start:end]
    changed = original.replace('static void install_embedded_devicetree(', 'static EFI_STATUS install_embedded_devicetree(', 1)
    if changed.count('                return;') != 1:
        raise ValueError('Unexpected optional-DTB branch')
    changed = changed.replace('                return;', '                return EFI_SUCCESS;', 1)
    old = '        if (err != EFI_SUCCESS)\n                log_error_status(err, "Error loading embedded devicetree, ignoring: %m");'
    new = '        if (err != EFI_SUCCESS)\n                return log_error_status(err, "Error loading embedded devicetree: %m");\n\n        return EFI_SUCCESS;'
    if changed.count(old) != 1:
        raise ValueError('Unexpected error handling')
    changed = changed.replace(old, new, 1)
    result = text[:start] + changed + text[end:]
    old_call = '        install_embedded_devicetree(loaded_image, sections, &dt_state);'
    new_call = ('        err = install_embedded_devicetree(loaded_image, sections, &dt_state);\n'
                '        if (err != EFI_SUCCESS)\n                return err;')
    if result.count(old_call) != 1:
        raise ValueError('Unexpected caller count')
    return result.replace(old_call, new_call, 1).encode()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--source', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    original = a.source.read_bytes()
    changed = patch(original)
    a.output.mkdir(parents=True, exist_ok=False)
    (a.output / 'stub.c').write_bytes(changed)
    (a.output / 'dtb-fail-closed.patch').write_text(''.join(difflib.unified_diff(
        original.decode().splitlines(True), changed.decode().splitlines(True),
        fromfile='a/src/boot/stub.c', tofile='b/src/boot/stub.c')))
    (a.output / 'report.json').write_text(json.dumps({
        'status': 'SOURCE PATCH PREPARED; NOT A BUILT OR QUALIFIED STUB',
        'source_sha256': PIN, 'patched_sha256': hashlib.sha256(changed).hexdigest(),
        'scope': 'Return embedded-DTB installation error and propagate it before addons/initrd/kernel start; absent optional DTB still allowed',
        'limits': 'Does not detect a wrong but successfully installed DTB, replace platform fixups, or qualify a new binary'}, indent=2) + '\n')
    print('Prepared audited source delta; binary and VM regression qualification still required')


if __name__ == '__main__':
    main()

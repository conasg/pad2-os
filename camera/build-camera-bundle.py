#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Assemble a private install candidate from hash-pinned, qualified artifacts.

This creates files only. It never contacts a tablet, installs a package or writes
boot partitions. The supplied libcamera DESTDIR must use /opt/caihong-camera.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--libcamera-root', type=Path, required=True)
p.add_argument('--artifacts', type=Path, required=True)
p.add_argument('--output', type=Path, required=True)
a = p.parse_args()
manifest = json.loads(a.artifacts.read_text())
assert not a.output.exists(), 'Output already exists; preserve the previous candidate'
assert (a.libcamera_root / 'opt/caihong-camera/lib/libcamera.so.0.7.2').is_file()
# Validate every input before creating a candidate directory.
for item in manifest['files']:
    source = Path(item['source'])
    dest = Path(item['destination'])
    assert not dest.is_absolute() and '..' not in dest.parts
    assert hashlib.sha256(source.read_bytes()).hexdigest() == item['sha256'], source
shutil.copytree(a.libcamera_root, a.output, symlinks=True)
for item in manifest['files']:
    dest = a.output / item['destination']
    dest.parent.mkdir(parents=True, exist_ok=True)
    assert not dest.exists(), dest
    shutil.copyfile(item['source'], dest)
    dest.chmod(int(item.get('mode', '644'), 8))
prefix = a.output / 'opt/caihong-camera'
(prefix / 'share/doc').mkdir(parents=True, exist_ok=True)
provenance = {**manifest, 'files': [{k: v for k, v in item.items() if k != 'source'} | {'sourceName': Path(item['source']).name} for item in manifest['files']]}
(prefix / 'share/doc/artifacts.json').write_text(json.dumps(provenance, indent=2) + '\n')
checks = []
for path in sorted(a.output.rglob('*')):
    if path.is_file() and not path.is_symlink() and path.relative_to(a.output).parts[0] != 'DEBIAN':
        checks.append(hashlib.sha256(path.read_bytes()).hexdigest() + '  ' + str(path.relative_to(a.output)))
(prefix / 'share/doc/installed.sha256').write_text('\n'.join(checks) + '\n')
print(f'Assembled {len(checks)} hash-pinned files. Candidate only; no installation performed.')

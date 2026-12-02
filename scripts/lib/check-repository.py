#!/usr/bin/env python3
"""Reject generated build trees and oversized objects before commits/pushes."""
import argparse
from pathlib import Path
import re
import subprocess

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--history', action='store_true')
a = p.parse_args()
root = Path(__file__).resolve().parents[2]
files = subprocess.check_output(['git', 'ls-files', '-s', '-z'], cwd=root).decode().split('\0')
object_ids = sorted({record.split()[1] for record in files if record})
sizes = dict(line.split() for line in subprocess.check_output(
    ['git', 'cat-file', '--batch-check=%(objectname) %(objectsize)'],
    input=('\n'.join(object_ids) + '\n').encode(), cwd=root).decode().splitlines())
errors = []
tracked_names = {record.split('\t', 1)[1] for record in files if record}
for record in files:
    if not record:
        continue
    metadata, name = record.split('\t', 1)
    oid = metadata.split()[1]
    size = int(sizes[oid])
    if name.startswith(('out/', 'build/', 'caihong-boot/build/')):
        errors.append('Generated build directory is tracked: ' + name)
    if name.startswith('blobs/') and not name.endswith(('/.gitkeep', '/README.md')):
        errors.append('Proprietary blob file is tracked: ' + name)
    if size > 25 * 1024**2:
        errors.append(f'File exceeds the 25 MiB source limit: {name}')
    if name.endswith(('.img', '.deb', '.ko', '.o', '.pyc')):
        errors.append('Generated binary is tracked: ' + name)
    if name.startswith('caihong-boot/linux/camera/kernel-driver/') and name.endswith(('.c', '.h')):
        source = subprocess.check_output(['git', 'show', ':' + name], cwd=root).decode()
        for included in re.findall(r'^\s*#include\s+"([^"]+)"', source, re.MULTILINE):
            dependency = (root / name).parent / included
            try:
                relative = str(dependency.resolve().relative_to(root))
            except ValueError:
                errors.append('Driver include escapes repository: ' + included)
                continue
            if relative not in tracked_names:
                errors.append(f'Untracked driver dependency: {name} -> {included}')
if a.history:
    objects = subprocess.check_output(['git', 'rev-list', '--objects', 'HEAD'], cwd=root)
    checked = subprocess.check_output(['git', 'cat-file', '--batch-check=%(objecttype) %(objectsize) %(rest)'], input=objects, cwd=root).decode()
    for row in checked.splitlines():
        fields = row.split(' ', 2)
        if fields[0] == 'blob' and int(fields[1]) > 100 * 1024**2:
            errors.append('History contains a GitHub-blocking object: ' + fields[2])
if errors:
    raise SystemExit('\n'.join(errors))
print('Repository contains source/reference inputs; no generated builds or oversized files.')

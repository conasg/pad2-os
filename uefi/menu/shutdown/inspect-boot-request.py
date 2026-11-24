#!/usr/bin/env python3
"""Inspect an existing regular-file misc snapshot; never open a live device.

Optional repair planning produces JSON only. It does not write a partition or
modify the snapshot. A pending recovery/update command is never auto-cleared.
"""
import argparse
import hashlib
import json
import os
import stat
from pathlib import Path


def read_snapshot(path):
    initial = os.stat(path, follow_symlinks=False)
    if not stat.S_ISREG(initial.st_mode):
        raise ValueError("only saved regular-file snapshots are accepted")
    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    try:
        s = os.fstat(fd)
        if not stat.S_ISREG(s.st_mode) or s.st_size not in (2048, 4096):
            raise ValueError('expected a regular 2048- or 4096-byte saved snapshot')
        b = os.read(fd, s.st_size + 1)
        if len(b) != s.st_size:
            raise ValueError('snapshot changed while reading')
        return b
    finally:
        os.close(fd)


def field(b):
    text, _, tail = b.partition(b'\0')
    return text.decode('ascii', errors='backslashreplace'), not any(tail)


def inspect(b, plan=False):
    if len(b) not in (2048, 4096):
        raise ValueError('wrong snapshot length')
    command, command_clean = field(b[:32])
    recovery, recovery_clean = field(b[64:832])
    stale_args = recovery == 'recovery\n--fastboot\n' and recovery_clean
    report = {'sha256': hashlib.sha256(b).hexdigest(), 'bytes': len(b),
              'command': command, 'recovery': recovery,
              'command_padding_zero': command_clean,
              'pending_command': bool(command),
              'dangling_fastboot_arguments': not command and stale_args,
              'test_preflight_clear': not any(b[:32]) and not any(b[64:832]),
              'device_access': False, 'writes': False}
    if plan:
        if command not in ('', 'boot-recovery') or not command_clean or not stale_args or any(b[32:64]):
            raise ValueError('not the recognized stale fastboot request; preserve it for review')
        after = bytes(32) + b[32:64] + bytes(768) + b[832:]
        changed = [i for i, (x, y) in enumerate(zip(b, after)) if x != y]
        report['offline_repair_plan'] = {
            'scope': 'command[0:32] and recovery[64:832] only, after separate live identity/backup checks',
            'status_stage_reserved_and_vendor_bytes_preserved': True,
            'changed_offsets': changed,
            'hypothetical_after_sha256': hashlib.sha256(after).hexdigest(),
            'executed': False}
    return report


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('snapshot', type=Path)
    p.add_argument('--plan-known-stale', action='store_true')
    p.add_argument('--strict-normal', action='store_true')
    a = p.parse_args()
    report = inspect(read_snapshot(a.snapshot), a.plan_known_stale)
    print(json.dumps(report, indent=2))
    raise SystemExit(1 if a.strict_normal and not report['test_preflight_clear'] else 0)

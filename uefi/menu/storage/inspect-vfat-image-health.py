#!/usr/bin/env python3
"""Strict read-only health gate for a quiescent regular FAT32 test image.

No block devices, repair flags, mount operations or write enablement. A clean
result is one future adapter prerequisite, not live ESP write authorization.
"""
import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import stat
import struct
import subprocess


def digest(fd):
    os.lseek(fd, 0, os.SEEK_SET)
    h = hashlib.sha256()
    while data := os.read(fd, 1024 * 1024):
        h.update(data)
    return h.hexdigest()


def inspect(image, fsck):
    fd = os.open(image, os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC)
    try:
        initial = os.fstat(fd)
        if not stat.S_ISREG(initial.st_mode) or initial.st_nlink != 1 or not 65536 <= initial.st_size <= 2**31:
            raise ValueError('Expected a bounded separate regular image; no block devices')
        fcntl.flock(fd, fcntl.LOCK_SH | fcntl.LOCK_NB)
        header = os.read(fd, 512)
        sector = struct.unpack_from('<H', header, 11)[0]
        sectors = struct.unpack_from('<I', header, 32)[0]
        track = struct.unpack_from('<H', header, 24)[0]
        volume_bytes = sector * sectors
        padding = initial.st_size - volume_bytes
        # mkfs.fat may round the volume down to a whole legacy track. Permit
        # only that bounded trailing pad; never infer an arbitrary partition.
        valid_extent = (sectors > 0 and padding >= 0 and
                        (padding == 0 or (1 <= track <= 63 and padding < track * sector)) and
                        sector > 0 and initial.st_size % sector == 0)
        if (header[82:90] != b'FAT32   ' or sector not in (512, 1024, 2048, 4096) or
            struct.unpack_from('<H', header, 19)[0] != 0 or not valid_extent):
            raise ValueError('Expected a whole FAT32 volume image, not GPT or an arbitrary file')
        before = digest(fd)
        command = [str(fsck), '-n', '/proc/self/fd/' + str(fd)]
        run = subprocess.run(command, pass_fds=(fd,), text=True, capture_output=True, timeout=60)
        after = digest(fd)
        final = os.fstat(fd)
        stable = before == after and (initial.st_size, initial.st_mtime_ns, initial.st_ctime_ns) == (final.st_size, final.st_mtime_ns, final.st_ctime_ns)
        status = 'PROBE_ERROR' if not stable or run.returncode not in (0, 1) else 'CLEAN' if run.returncode == 0 else 'NEEDS_MAINTENANCE'
        return {'status': status, 'health_gate_passed': status == 'CLEAN', 'input_sha256_before': before,
                'container_bytes': initial.st_size, 'fat_volume_bytes': volume_bytes, 'trailing_pad_bytes': padding,
                'input_sha256_after': after, 'input_unchanged': stable, 'fsck_returncode': run.returncode,
                'command': command, 'fsck_sha256': hashlib.sha256(Path(fsck).read_bytes()).hexdigest(),
                'stdout': run.stdout, 'stderr': run.stderr, 'repairs_requested': False,
                'scope': __doc__}
    finally:
        os.close(fd)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--image', type=Path, required=True)
    p.add_argument('--fsck', type=Path, default=Path('/usr/sbin/fsck.fat'))
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    if a.output.exists():
        raise ValueError('Output report must be new')
    result = inspect(a.image, a.fsck.resolve(strict=True))
    with a.output.open('x') as f:
        json.dump(result, f, indent=2)
        f.write('\n')
    print(result['status'])
    return 0 if result['health_gate_passed'] else 2


if __name__ == '__main__':
    raise SystemExit(main())

#!/usr/bin/env python3
"""Receive a gzip-compressed read-only recovery stream into an exclusive host-side backup.
The source must already be unmounted/read-only and independently hashed.
Does not issue any device commands. Failed transfers retain .partial evidence.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import socket
import time
import zlib


def receive(stream, output, expected_bytes, expected_sha):
    output = Path(output)
    partial = output.with_name(output.name + '.partial')
    manifest = output.with_name(output.name + '.verified.json')
    if expected_bytes <= 0 or len(expected_sha) != 64 or any(c not in '0123456789abcdef' for c in expected_sha):
        raise ValueError('invalid size or SHA256')
    if output.exists() or partial.exists() or manifest.exists():
        raise FileExistsError('refusing to replace any backup/evidence file')
    if shutil.disk_usage(output.parent).free < expected_bytes + 1024**3:
        raise OSError('insufficient host free space with 1 GiB reserve')
    digest = hashlib.sha256()
    count = 0
    wire_bytes = 0
    decoder = zlib.decompressobj(31)
    last = time.monotonic()
    with partial.open('xb') as f:
        while True:
            wire = stream.recv(1024*1024)
            if not wire:
                break
            wire_bytes += len(wire)
            pending = wire
            while pending:
                data = decoder.decompress(pending, min(4*1024**2, expected_bytes-count+1))
                pending = decoder.unconsumed_tail
                if decoder.unused_data:
                    raise ValueError('trailing gzip data')
                if len(data) > expected_bytes-count:
                    raise ValueError('decompressed stream too large')
                f.write(data)
                digest.update(data)
                count += len(data)
            if time.monotonic()-last >= 30:
                print(f'Received {count}/{expected_bytes} bytes', flush=True)
                last = time.monotonic()
        if not decoder.eof:
            raise ValueError('truncated gzip stream')
        f.flush()
        os.fsync(f.fileno())
    if count != expected_bytes or digest.hexdigest() != expected_sha:
        raise ValueError('incomplete transfer or source checksum mismatch; retained .partial')
    # Independent host reread, not just a checksum of the network stream.
    with partial.open('rb') as f:
        readback = hashlib.file_digest(f, 'sha256').hexdigest()
    if readback != expected_sha:
        raise ValueError('host readback mismatch; retained .partial')
    # Atomic no-overwrite publication on the same filesystem.
    os.link(partial, output)
    partial.unlink()
    report = {'bytes': count, 'compressedBytes': wire_bytes, 'sourceSHA256': expected_sha,
              'streamSHA256': digest.hexdigest(), 'hostReadbackSHA256': readback,
              'status': 'byte-verified; source consistency depends on recovery preflight'}
    with manifest.open('x') as f:
        json.dump(report, f, indent=2)
        f.write('\n')
        f.flush()
        os.fsync(f.fileno())
    return report


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--host', default='172.16.42.1')
    p.add_argument('--port', type=int, default=19004)
    p.add_argument('--bytes', type=int, required=True)
    p.add_argument('--sha256', required=True)
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    with socket.create_connection((a.host, a.port), timeout=120) as stream:
        print(json.dumps(receive(stream, a.output, a.bytes, a.sha256), indent=2))


if __name__ == '__main__':
    main()

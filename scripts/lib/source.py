#!/usr/bin/env python3
"""Recover pinned source from upstream archives and verify every source byte.

--verify-only works on macOS without extracting a case-sensitive Linux tree.
Preparing a full kernel tree requires a case-sensitive filesystem (e.g. Docker).
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request

HERE = Path(__file__).resolve().parent


def sha(data):
    return hashlib.sha256(data).hexdigest()


def tree_hash(entries):
    return sha(json.dumps(entries, sort_keys=True, separators=(',', ':')).encode())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('component', choices=['kernel', 'camera-base', 'camera', 'desktop'])
    parser.add_argument('--archive', type=Path)
    parser.add_argument('--cache', type=Path, default=HERE.parent / 'build/repro-downloads')
    parser.add_argument('--output', type=Path)
    parser.add_argument('--verify-only', action='store_true')
    args = parser.parse_args()
    recipe = HERE / args.component
    manifest = json.loads((recipe / 'source.json').read_text())
    patch = recipe / 'source.patch'
    if sha(patch.read_bytes()) != manifest['sourcePatchSHA256']:
        raise SystemExit('Source patch checksum mismatch')
    archive = args.archive
    if archive is None:
        args.cache.mkdir(parents=True, exist_ok=True)
        archive = args.cache / (args.component + '.tar')
        if not archive.exists():
            pending = archive.with_suffix('.part')
            try:
                urllib.request.urlretrieve(manifest['baseURL'], pending)
                if sha(pending.read_bytes()) != manifest['baseArchiveSHA256']:
                    raise SystemExit('Downloaded upstream archive checksum mismatch')
                pending.rename(archive)
            finally:
                pending.unlink(missing_ok=True)
    if sha(archive.read_bytes()) != manifest['baseArchiveSHA256']:
        raise SystemExit('Upstream archive checksum mismatch')
    if not args.verify_only and args.output is None:
        parser.error('--output is required unless --verify-only is used')
    changed = {row['path'] for row in manifest['files']}
    with tempfile.TemporaryDirectory(prefix='caihong-source-') as temporary:
        work = Path(temporary) if args.verify_only else args.output.resolve()
        if not args.verify_only:
            if work.exists():
                raise SystemExit('Output must not exist; use a new directory')
            work.mkdir(parents=True)
            probe = work / '.case-check'
            probe.write_text('case-sensitive')
            collision = (work / '.CASE-CHECK').exists()
            probe.unlink()
            if collision:
                work.rmdir()
                raise SystemExit('Use a case-sensitive Linux filesystem, not a macOS bind mount')
        base = {}
        with tarfile.open(archive, 'r|*') as source:
            for member in source:
                name = '/'.join(member.name.split('/')[1:]).rstrip('/')
                if not name or member.isdir():
                    continue
                relative = Path(name)
                if relative.is_absolute() or '..' in relative.parts:
                    raise SystemExit('Unsafe upstream archive path')
                target = work / relative
                write = not args.verify_only or name in changed
                if member.isfile():
                    data = source.extractfile(member).read()
                    base[name] = {'sha256': sha(data), 'mode': member.mode, 'type': 'file'}
                    if write:
                        target.parent.mkdir(parents=True, exist_ok=True)
                        target.write_bytes(data)
                        target.chmod(member.mode)
                elif member.issym():
                    base[name] = {'target': member.linkname, 'mode': 0o777, 'type': 'symlink'}
                    # The archive is hash-pinned; keep links without following them.
                    if write:
                        target.parent.mkdir(parents=True, exist_ok=True)
                        target.symlink_to(member.linkname)
                else:
                    raise SystemExit('Unsupported upstream archive member: ' + name)
        if tree_hash(base) != manifest['baseTreeSHA256']:
            raise SystemExit('Upstream source-tree hash mismatch')
        subprocess.run(['patch', '-p1', '--batch', '--fuzz=0', '-i', str(patch)],
                       cwd=work, check=True, stdout=subprocess.DEVNULL)
        result = dict(base)
        for row in manifest['files']:
            path = work / row['path']
            expected = row['after']
            if expected is None:
                if row['before'].get('sha256') == sha(b''):
                    path.unlink(missing_ok=True)
                if path.exists() or path.is_symlink():
                    raise SystemExit('Source deletion failed: ' + row['path'])
                result.pop(row['path'], None)
            else:
                if expected['sha256'] == sha(b'') and not path.exists():
                    path.parent.mkdir(parents=True, exist_ok=True)
                    path.touch()
                actual = {'sha256': sha(path.read_bytes()), 'mode': expected['mode'], 'type': 'file'}
                if actual != expected:
                    raise SystemExit('Patched source checksum mismatch: ' + row['path'])
                path.chmod(expected['mode'])
                result[row['path']] = actual
        for name, mode in manifest['fileModes'].items():
            result[name] = {**result[name], 'mode': mode}
            path = work / name
            if not args.verify_only and not path.is_symlink():
                path.chmod(mode)
        if tree_hash(result) != manifest['resultTreeSHA256']:
            raise SystemExit('Complete reconstructed source-tree hash mismatch')
        print(f'{args.component}: {len(result)} source files verified; patch applied with zero fuzz')
        if not args.verify_only:
            shutil.copyfile(recipe / 'source.json', work / '.caihong-source.json')


if __name__ == '__main__':
    main()

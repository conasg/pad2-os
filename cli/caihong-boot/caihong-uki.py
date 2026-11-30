#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""UKI verification, atomic ESP publication, and two-version retention helper.

Invoked by caihong-boot (which owns the ESP flock, mount quiesce, blockdev
RO/RW envelope, and fsck.fat -n verification). Never touches block devices
or mounts directly.
"""
import argparse
import ctypes
import errno
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import secrets
import stat
import subprocess
import sys
import tempfile

INSTALLATION_DEFAULT = 'pad2-debian'
MAX_IMAGE = 256 * 1024 * 1024
SPACE_RESERVE = 8 * 1024 * 1024
DIR_FLAGS = os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW | os.O_CLOEXEC
FILE_FLAGS = os.O_NOFOLLOW | os.O_CLOEXEC


def load_helper(name: str):
    candidates = [
        Path(__file__).resolve().with_name(name + '.py'),
        Path(__file__).resolve().parent.parent.parent / 'uefi/menu/storage' / (name + '.py'),
    ]
    for path in candidates:
        if path.is_file():
            spec = importlib.util.spec_from_file_location(name.replace('-', '_'), path)
            mod = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(mod)
            return mod
    raise FileNotFoundError(f'Helper module not found: {name}.py')


def verify_uki_file(image_path: Path, expected_release: str | None = None) -> dict:
    raw = image_path.read_bytes()
    if not 64 <= len(raw) <= MAX_IMAGE:
        raise ValueError(f'UKI size out of bounds: {len(raw)}')
    verifier = load_helper('verify-uki')
    expected = {'.uname': expected_release.encode('utf-8')} if expected_release else {}
    info = verifier.verify(raw, expected)
    for sec in ('.linux', '.initrd', '.dtb', '.cmdline', '.osrel', '.uname'):
        if sec not in info['sections']:
            raise ValueError(f'Incomplete Pad2 UKI: missing {sec}')
    # Extract .uname directly from the verified section bounds.
    uname_sec = info['sections']['.uname']
    # verify-uki returns section virtual_size/sha256; read actual .uname string cleanly:
    release = expected_release or extract_pe_section(raw, '.uname').rstrip(b'\0').decode('utf-8').strip()
    if not release or not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9._+-]{0,79}', release):
        raise ValueError(f'Invalid UKI .uname release: {release!r}')
    return {
        'sha256': hashlib.sha256(raw).hexdigest(),
        'bytes': len(raw),
        'release': release,
        'sections': info['sections'],
    }


def extract_pe_section(data: bytes, wanted: str) -> bytes:
    import struct
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    nsec = struct.unpack_from('<H', data, pe + 6)[0]
    opt = struct.unpack_from('<H', data, pe + 20)[0]
    table = pe + 24 + opt
    for i in range(nsec):
        off = table + i * 40
        name = data[off:off + 8].split(b'\0', 1)[0].decode('ascii', errors='ignore')
        if name == wanted:
            vsize, _, rsize, ptr = struct.unpack_from('<IIII', data, off + 8)
            return data[ptr:ptr + min(vsize, rsize)]
    raise ValueError(f'PE section {wanted} not found')


def run_store_tool(tool: str, args: list[str]) -> dict:
    out = subprocess.check_output([tool, *args], text=True)
    return json.loads(out)


def rename_noreplace(dir_fd: int, src: str, dst: str) -> None:
    if sys.platform == 'linux':
        libc = ctypes.CDLL(None, use_errno=True)
        renameat2 = libc.renameat2
        renameat2.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_uint]
        renameat2.restype = ctypes.c_int
        if renameat2(dir_fd, os.fsencode(src), dir_fd, os.fsencode(dst), 1):
            code = ctypes.get_errno()
            raise OSError(code, os.strerror(code), dst)
    else:
        # Fallback for macOS host unit tests only.
        try:
            os.stat(dst, dir_fd=dir_fd, follow_symlinks=False)
            raise FileExistsError(errno.EEXIST, os.strerror(errno.EEXIST), dst)
        except FileNotFoundError:
            os.rename(src, dst, src_dir_fd=dir_fd, dst_dir_fd=dir_fd)


def digest_fd(fd: int) -> str:
    os.lseek(fd, 0, os.SEEK_SET)
    h = hashlib.sha256()
    while chunk := os.read(fd, 1024 * 1024):
        h.update(chunk)
    return h.hexdigest()


def encode_efi_option(identity: dict, label: str, efi_path: str) -> bytes:
    me = load_helper('managed-entries')
    encoded = me.encode({'entries': [dict(identity, number=0, label=label, kind='efi', path=efi_path)]}, 1)
    at = 32
    end = 32 + int.from_bytes(encoded[12:16], 'little')
    while at < end:
        kind = int.from_bytes(encoded[at:at + 2], 'little')
        size = int.from_bytes(encoded[at + 4:at + 8], 'little')
        if kind == 4:
            return encoded[at + 8:at + 8 + size]
        at += 8 + size + (-size) % 4
    raise RuntimeError('Failed to encode EFI_LOAD_OPTION')


def efi_basename(efi_path: str) -> str | None:
    norm = efi_path.replace('/', '\\')
    prefix = '\\EFI\\Linux\\'
    if norm.lower().startswith(prefix.lower()):
        name = norm[len(prefix):]
        if name and '\\' not in name and '/' not in name:
            return name
    return None


def cmd_verify(args) -> None:
    info = verify_uki_file(args.image, args.release)
    if not args.skip_module_check:
        mod_dir = Path(args.modules_root) / info['release']
        if not (mod_dir / 'modules.dep').is_file():
            raise SystemExit(
                f"Coherence error: {mod_dir / 'modules.dep'} is missing for UKI release {info['release']}. "
                'Install matching kernel modules first (or pass --skip-module-check explicitly).'
            )
    print(json.dumps(info, indent=2))


def cmd_install(args) -> None:
    info = verify_uki_file(args.image, args.release)
    release = info['release']
    sha = info['sha256']
    size = info['bytes']
    installation = args.installation
    if not re.fullmatch(r'[a-z0-9][a-z0-9-]{0,31}', installation):
        raise ValueError(f'Invalid installation prefix: {installation}')
    filename = f'{installation}-{release}-{sha[:16]}.efi'
    efi_path = f'\\EFI\\Linux\\{filename}'
    m = re.search(r'-g([0-9a-f]{7})[0-9a-f]*(?:-dirty)?$', release)
    default_label = f'Debian {m.group(1)}' if m else f'Debian {release}'
    label = args.label or default_label
    if len(label) > 60:
        label = label[:60]

    identity = {
        'partition': args.part_number,
        'start': args.part_start,
        'size': args.part_size,
        'guid': args.part_guid,
    }
    option_bytes = encode_efi_option(identity, label, efi_path)

    esp = Path(args.esp_mount)
    linux_dir = esp / 'EFI/Linux'
    pad2_dir = esp / 'EFI/PAD2'
    linux_dir.mkdir(parents=True, exist_ok=True)
    slots = [str(pad2_dir / 'BOOT0.BIN'), str(pad2_dir / 'BOOT1.BIN')]

    # Confirm the boot store is healthy before touching any payload file.
    before = run_store_tool(args.tool, ['--list', *slots])
    if not before['order'] or not 0 <= before['timeout'] <= 60:
        raise RuntimeError('Existing boot store is invalid')

    linux_fd = os.open(linux_dir, DIR_FLAGS)
    stage_name = None
    try:
        try:
            existing_fd = os.open(filename, os.O_RDONLY | FILE_FLAGS, dir_fd=linux_fd)
            try:
                st = os.fstat(existing_fd)
                if not stat.S_ISREG(st.st_mode) or st.st_size != size or digest_fd(existing_fd) != sha:
                    raise RuntimeError(f'Conflicting immutable target already exists: {filename}')
            finally:
                os.close(existing_fd)
        except FileNotFoundError:
            vfs = os.fstatvfs(linux_fd)
            free_bytes = vfs.f_bavail * vfs.f_frsize
            needed = size + SPACE_RESERVE
            if free_bytes < needed:
                raise OSError(errno.ENOSPC, f'Insufficient ESP space: {free_bytes} < {needed}')
            stage_name = f'.pad2-stage-{secrets.token_hex(8)}.tmp'
            src_data = args.image.read_bytes()
            stage_fd = os.open(stage_name, os.O_RDWR | os.O_CREAT | os.O_EXCL | FILE_FLAGS, 0o644, dir_fd=linux_fd)
            try:
                view = memoryview(src_data)
                pos = 0
                while pos < len(view):
                    n = os.write(stage_fd, view[pos:pos + 1024 * 1024])
                    if not n:
                        raise OSError(errno.EIO, 'Short zero write')
                    pos += n
                os.fsync(stage_fd)
                if digest_fd(stage_fd) != sha:
                    raise RuntimeError('Staged UKI readback SHA-256 mismatch')
            finally:
                os.close(stage_fd)
            rename_noreplace(linux_fd, stage_name, filename)
            stage_name = None
            os.fsync(linux_fd)

        # Final readback verification before committing registry reference.
        final_fd = os.open(filename, os.O_RDONLY | FILE_FLAGS, dir_fd=linux_fd)
        try:
            if digest_fd(final_fd) != sha:
                raise RuntimeError('Published UKI changed before registry commit')
            os.fsync(final_fd)
        finally:
            os.close(final_fd)
        os.fsync(linux_fd)

        # Commit entry via boot-store-tool --append (never changes default or Android).
        with tempfile.TemporaryDirectory(prefix='pad2-opt-') as td:
            opt_file = Path(td) / 'option.bin'
            opt_file.write_bytes(option_bytes)
            appended = run_store_tool(args.tool, ['--append', *slots, str(opt_file)])
        new_num = appended['appended_number']

        if args.set_default:
            run_store_tool(args.tool, ['--default', *slots, str(new_num)])

        # Retention pruning runs ONLY after the new UKI is durably committed.
        pruned_entries = []
        unlinked_files = []
        if args.keep > 0:
            pruned_entries, unlinked_files = prune_retention(
                args.tool, slots, linux_fd, installation, args.keep,
                keep_numbers={new_num},
                running_release=args.running_release,
            )

        after = run_store_tool(args.tool, ['--list', *slots])
        print(json.dumps({
            'status': 'INSTALLED',
            'path': efi_path,
            'filename': filename,
            'release': release,
            'sha256': sha,
            'bytes': size,
            'entry_number': new_num,
            'already_present': appended['already_present'],
            'pruned_entries': pruned_entries,
            'unlinked_files': unlinked_files,
            'registry': after,
        }, indent=2))
    finally:
        if stage_name is not None:
            try:
                os.unlink(stage_name, dir_fd=linux_fd)
                os.fsync(linux_fd)
            except OSError:
                pass
        os.close(linux_fd)


def prune_retention(tool: str, slots: list[str], linux_fd: int, installation: str,
                    keep: int, keep_numbers: set[int], running_release: str | None) -> tuple[list[int], list[str]]:
    state = run_store_tool(tool, ['--list', *slots])
    prefix = f'{installation}-'
    owned = []
    for entry in state['entries']:
        if entry.get('kind') != 'efi':
            continue
        base = efi_basename(entry.get('path', ''))
        if base and base.startswith(prefix) and base.endswith('.efi'):
            owned.append((entry['number'], base))

    # Keep the newest `keep` owned UKI entries (order in BootOrder appends newest last),
    # always preserving `keep_numbers` and any entry matching the currently running kernel.
    protected = set(keep_numbers)
    if running_release:
        run_prefix = f'{installation}-{running_release}-'
        for num, base in owned:
            if base.startswith(run_prefix):
                protected.add(num)

    # Walk newest-to-oldest to fill the retention quota.
    retained = set(protected)
    for num, _ in reversed(owned):
        if len(retained) >= keep:
            break
        retained.add(num)

    pruned_entries = []
    for num, _ in owned:
        if num in retained:
            continue
        run_store_tool(tool, ['--remove', *slots, str(num)])
        pruned_entries.append(num)

    # Unlink ONLY owned files that are no longer referenced by ANY registry entry.
    final_state = run_store_tool(tool, ['--list', *slots])
    referenced = set()
    for entry in final_state['entries']:
        base = efi_basename(entry.get('path', ''))
        if base:
            referenced.add(base.lower())

    unlinked = []
    for name in sorted(os.listdir(linux_fd)):
        if not (name.startswith(prefix) and name.endswith('.efi')):
            continue
        if name.lower() in referenced:
            continue
        os.unlink(name, dir_fd=linux_fd)
        unlinked.append(name)
    if unlinked:
        os.fsync(linux_fd)
    return pruned_entries, unlinked


def cmd_remove(args) -> None:
    esp = Path(args.esp_mount)
    linux_dir = esp / 'EFI/Linux'
    slots = [str(esp / 'EFI/PAD2/BOOT0.BIN'), str(esp / 'EFI/PAD2/BOOT1.BIN')]
    before = run_store_tool(args.tool, ['--list', *slots])
    target = next((e for e in before['entries'] if e['number'] == args.number), None)
    if not target:
        raise SystemExit(f'Entry {args.number} not found')
    if target['kind'] != 'efi':
        raise SystemExit(f'Refusing to remove protected {target["kind"]} entry {args.number}')
    base = efi_basename(target.get('path', ''))
    if args.running_release and base and base.startswith(f'{args.installation}-{args.running_release}-') and not args.force:
        raise SystemExit(f'Refusing to remove currently running kernel UKI {base} (pass --force to override)')

    after = run_store_tool(args.tool, ['--remove', *slots, str(args.number)])
    unlinked = []
    if base and linux_dir.is_dir():
        referenced = {
            (efi_basename(e.get('path', '')) or '').lower()
            for e in after['entries']
        }
        if base.lower() not in referenced:
            linux_fd = os.open(linux_dir, DIR_FLAGS)
            try:
                try:
                    os.unlink(base, dir_fd=linux_fd)
                    os.fsync(linux_fd)
                    unlinked.append(base)
                except FileNotFoundError:
                    pass
            finally:
                os.close(linux_fd)
    print(json.dumps({'status': 'REMOVED', 'entry_number': args.number, 'unlinked_files': unlinked, 'registry': after}, indent=2))


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    sub = p.add_subparsers(dest='cmd', required=True)

    pv = sub.add_parser('verify')
    pv.add_argument('--image', type=Path, required=True)
    pv.add_argument('--release')
    pv.add_argument('--modules-root', default='/usr/lib/modules')
    pv.add_argument('--skip-module-check', action='store_true')

    pi = sub.add_parser('install')
    pi.add_argument('--image', type=Path, required=True)
    pi.add_argument('--esp-mount', required=True)
    pi.add_argument('--tool', default='/usr/local/sbin/boot-store-tool')
    pi.add_argument('--part-number', type=int, required=True)
    pi.add_argument('--part-start', type=int, required=True)
    pi.add_argument('--part-size', type=int, required=True)
    pi.add_argument('--part-guid', required=True)
    pi.add_argument('--installation', default=INSTALLATION_DEFAULT)
    pi.add_argument('--release')
    pi.add_argument('--label')
    pi.add_argument('--keep', type=int, default=2)
    pi.add_argument('--running-release', default=None)
    pi.add_argument('--set-default', action='store_true')

    pr = sub.add_parser('remove')
    pr.add_argument('--number', type=int, required=True)
    pr.add_argument('--esp-mount', required=True)
    pr.add_argument('--tool', default='/usr/local/sbin/boot-store-tool')
    pr.add_argument('--installation', default=INSTALLATION_DEFAULT)
    pr.add_argument('--running-release', default=None)
    pr.add_argument('--force', action='store_true')

    args = p.parse_args()
    if args.cmd == 'verify':
        cmd_verify(args)
    elif args.cmd == 'install':
        cmd_install(args)
    elif args.cmd == 'remove':
        cmd_remove(args)


if __name__ == '__main__':
    main()

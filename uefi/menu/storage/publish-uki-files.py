#!/usr/bin/env python3
"""Descriptor-relative immutable file publication engine, without a CLI.

This module performs file writes, not authorization. Its wrappers must retain
an offline sandbox lease or the actual supervised mounted-root grant and bound
checkpoint channel. No block opens, mount, protection changes or default edits.
"""
import argparse
import ctypes
import errno
import fcntl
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

MAX_IMAGE = 256 * 1024 * 1024
SPACE_RESERVE = 8 * 1024 * 1024
DIR_FLAGS = os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW | os.O_CLOEXEC
FILE_FLAGS = os.O_NOFOLLOW | os.O_CLOEXEC


def load(name):
    spec = importlib.util.spec_from_file_location(name.replace('-', '_'), Path(__file__).with_name(name + '.py'))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def regular(fd, low, high):
    s = os.fstat(fd)
    if not stat.S_ISREG(s.st_mode) or s.st_nlink != 1 or not low <= s.st_size <= high:
        raise ValueError('Expected a separate bounded regular file')
    return s


def read_fd(fd, limit):
    os.lseek(fd, 0, os.SEEK_SET)
    parts, total = [], 0
    while True:
        data = os.read(fd, min(1024 * 1024, limit + 1 - total))
        if not data:
            return b''.join(parts)
        parts.append(data)
        total += len(data)
        if total > limit:
            raise ValueError('File grew beyond its bound')


def digest_fd(fd):
    os.lseek(fd, 0, os.SEEK_SET)
    h = hashlib.sha256()
    total = 0
    while data := os.read(fd, 1024 * 1024):
        total += len(data)
        if total > MAX_IMAGE:
            raise ValueError('Published file grew beyond its bound')
        h.update(data)
    return h.hexdigest()


def no_replace(directory, source, target):
    libc = ctypes.CDLL(None, use_errno=True)
    try:
        rename = libc.renameat2
    except AttributeError as error:
        raise OSError(errno.ENOSYS, 'renameat2 required; no overwriting fallback') from error
    rename.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_uint]
    rename.restype = ctypes.c_int
    if rename(directory, os.fsencode(source), directory, os.fsencode(target), 1):
        code = ctypes.get_errno()
        raise OSError(code, os.strerror(code), target)


def publish_files(root_descriptor, image, expected_sha, installation, release, label, identity, writer, checkpoint=lambda name: None,
            *, intent=None, transaction=None):
    if sys.platform != 'linux':
        raise RuntimeError('Linux sandbox implementation required')
    if (intent is None) != (transaction is None) or (intent is not None and (not callable(intent) or type(transaction) is not str or not re.fullmatch('[0-9a-f]{32}', transaction))):
        raise ValueError('Intent observer requires an explicit transaction identity')
    if not isinstance(identity, dict) or set(identity) != {'partition', 'start', 'size', 'guid'}:
        raise ValueError('Expected only ESP partition identity fields')
    if not re.fullmatch('[a-z0-9][a-z0-9-]{0,31}', installation):
        raise ValueError('Invalid installation token')
    if not re.fullmatch('[A-Za-z0-9][A-Za-z0-9._+-]{0,79}', release):
        raise ValueError('Invalid release')
    if not re.fullmatch('[0-9a-f]{64}', expected_sha):
        raise ValueError('Expected full SHA256 required')
    filename = installation + '-' + release + '-' + expected_sha[:16] + '.efi'
    option_config = {'entries': [dict(identity, number=0, label=label, kind='efi',
                                      path='\\EFI\\Linux\\' + filename)]}
    encoded = load('managed-entries').encode(option_config, 1)
    # The generator creates one known option after BootOrder and Timeout.
    at = 32
    option = None
    while at < 32 + int.from_bytes(encoded[12:16], 'little'):
        kind, size = int.from_bytes(encoded[at:at+2], 'little'), int.from_bytes(encoded[at+4:at+8], 'little')
        if kind == 4:
            option = encoded[at+8:at+8+size]
        at += 8 + size + (-size) % 4
    assert option is not None
    source = os.open(image, os.O_RDONLY | FILE_FLAGS)
    try:
        regular(source, 64, MAX_IMAGE)
        contents = read_fd(source, MAX_IMAGE)
    finally:
        os.close(source)
    if hashlib.sha256(contents).hexdigest() != expected_sha:
        raise ValueError('Selected image hash mismatch')
    view = load('verify-uki').verify(contents, {'.uname': release.encode('utf-8')})
    if not all(n in view['sections'] for n in ('.linux', '.initrd', '.dtb', '.cmdline', '.osrel', '.uname')):
        raise ValueError('Incomplete Pad2 UKI profile')
    rootfd = os.dup(root_descriptor)
    os.set_inheritable(rootfd, False)
    if not stat.S_ISDIR(os.fstat(rootfd).st_mode):
        os.close(rootfd);raise ValueError('Opened publication directory required')
    opened = [rootfd]
    stage, stage_identity, linuxfd = None, None, None
    try:
        efi = os.open('EFI', DIR_FLAGS, dir_fd=rootfd)
        opened.append(efi)
        linuxfd = os.open('Linux', DIR_FLAGS, dir_fd=efi)
        opened.append(linuxfd)
        pad = os.open('PAD2', DIR_FLAGS, dir_fd=efi)
        opened.append(pad)
        if len({os.fstat(fd).st_dev for fd in (rootfd, efi, linuxfd, pad)}) != 1:
            raise ValueError('Sandbox directories cross filesystems')
        slots = ['/proc/self/fd/' + str(pad) + '/BOOT' + str(n) + '.BIN' for n in (0, 1)]
        # Refuse an invalid/uninitialized store before any payload write.
        old = subprocess.run([str(writer), '--inspect', *slots], pass_fds=(pad,), check=True, text=True, capture_output=True)
        old = json.loads(old.stdout)
        if not old['order'] or not 0 <= old['timeout'] <= 60:
            raise ValueError('No usable existing default/settings to preserve')
        checkpoint('validated')
        try:
            targetfd = os.open(filename, os.O_RDWR | FILE_FLAGS, dir_fd=linuxfd)
        except FileNotFoundError:
            space = os.fstatvfs(linuxfd)
            if space.f_flag & os.ST_RDONLY:
                raise OSError(errno.EROFS, 'Sandbox filesystem is read-only')
            block = space.f_frsize
            if block <= 0:
                raise ValueError('Invalid filesystem allocation unit')
            required = ((len(contents) + block - 1) // block) * block + SPACE_RESERVE
            if space.f_bavail * block < required:
                raise OSError(errno.ENOSPC, 'Insufficient staging space plus reserved headroom')
            stage = '.pad2-stage-' + (transaction + '-' if transaction is not None else '') + secrets.token_hex(12) + '.tmp'
            if intent is not None:
                protocol = load('publish-intent')
                request = {'format': protocol.FORMAT, 'event': 'stage_create', 'transaction': transaction,
                           'stage': stage, 'target': filename, 'image_sha256': expected_sha,
                           'image_bytes': len(contents), 'installation': installation, 'release': release,
                           'identity': dict(identity)}
                before = protocol.digest(request)
                acknowledgement = intent(request)
                if protocol.digest(request) != before:
                    raise ValueError('Intent observer changed the request')
                protocol.validate_ack(request, acknowledgement)
            stagefd = os.open(stage, os.O_RDWR | os.O_CREAT | os.O_EXCL | FILE_FLAGS, 0o644, dir_fd=linuxfd)
            opened.append(stagefd)  # Pin inode identity through rename/cleanup, including on VFAT.
            created = os.fstat(stagefd)
            stage_identity = (created.st_dev, created.st_ino)
            checkpoint('stage_created')
            for at in range(0, len(contents), 1024 * 1024):
                block = memoryview(contents)[at:at+1024*1024]
                while block:
                    written = os.write(stagefd, block)
                    if not written:
                        raise OSError(errno.EIO, 'Zero-length stage write')
                    block = block[written:]
                checkpoint('copy_chunk')
            os.fsync(stagefd)
            checkpoint('image_flushed')
            if regular(stagefd, len(contents), len(contents)).st_dev != os.fstat(linuxfd).st_dev or digest_fd(stagefd) != expected_sha:
                raise ValueError('Stage readback mismatch')
            checkpoint('image_verified')
            checkpoint('before_publish')
            current = os.stat(stage, dir_fd=linuxfd, follow_symlinks=False)
            if not stat.S_ISREG(current.st_mode) or current.st_nlink != 1 or (current.st_dev, current.st_ino) != stage_identity:
                raise ValueError('Owned staging pathname was replaced')
            no_replace(linuxfd, stage, filename)
            stage = None
            checkpoint('published')
            targetfd = os.open(filename, os.O_RDWR | FILE_FLAGS, dir_fd=linuxfd)
        try:
            regular(targetfd, len(contents), len(contents))
            if digest_fd(targetfd) != expected_sha:
                raise ValueError('Immutable destination differs from selected image')
            os.fsync(targetfd)
        finally:
            os.close(targetfd)
        os.fsync(linuxfd)
        checkpoint('directory_flushed')
        checkpoint('before_registry')
        # A checkpoint/fault may have changed the file. Verify the published
        # pathname again before allowing any registry reference to be committed.
        final = os.open(filename, os.O_RDONLY | FILE_FLAGS, dir_fd=linuxfd)
        try:
            regular(final, len(contents), len(contents))
            if digest_fd(final) != expected_sha:
                raise ValueError('Published image changed before registration')
        finally:
            os.close(final)
        with tempfile.TemporaryDirectory(prefix='pad2-entry-') as temp:
            option_path = Path(temp) / 'option.bin'
            option_path.write_bytes(option)
            result = subprocess.run([str(writer), '--append', *slots, str(option_path)], pass_fds=(pad,),
                                    check=True, text=True, capture_output=True)
            record = json.loads(result.stdout)
        checkpoint('registry_committed')
        return {'status': 'FILES PUBLISHED', 'path': '\\EFI\\Linux\\' + filename,
                'image_sha256': expected_sha, 'registry': record,
                'scope': 'No mount/device operations or default change; no power-loss or tablet qualification'}
    finally:
        try:
            if stage is not None and stage_identity is not None and linuxfd is not None:
                try:
                    current = os.stat(stage, dir_fd=linuxfd, follow_symlinks=False)
                except FileNotFoundError:
                    pass
                else:
                    if not stat.S_ISREG(current.st_mode) or current.st_nlink != 1 or (current.st_dev, current.st_ino) != stage_identity:
                        raise ValueError('Refusing cleanup of replaced staging pathname')
                    os.unlink(stage, dir_fd=linuxfd)
                    os.fsync(linuxfd)
        finally:
            for fd in reversed(opened):
                os.close(fd)



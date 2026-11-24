#!/usr/bin/env python3
"""Offline wrapper for immutable publication; a sandbox marker is mandatory.

Never opens block devices, mounts filesystems or enables writes. Live workers
use their separately validated inherited mount grant, not this CLI.
"""
import argparse
import fcntl
import importlib.util
import json
import os
from pathlib import Path
import sys


def load(name):
    spec=importlib.util.spec_from_file_location(name.replace('-','_'),Path(__file__).with_name(name+'.py'))
    result=importlib.util.module_from_spec(spec);spec.loader.exec_module(result);return result


_files=load('publish-uki-files')
DIR_FLAGS,FILE_FLAGS=_files.DIR_FLAGS,_files.FILE_FLAGS
regular,read_fd=_files.regular,_files.read_fd


def publish(root, image, expected_sha, installation, release, label, identity, writer, checkpoint=lambda name: None,
            *, intent=None, transaction=None):
    if sys.platform != 'linux':raise RuntimeError('Linux sandbox implementation required')
    rootfd=os.open(root,DIR_FLAGS);lock=-1
    try:
        marker=os.open('.pad2-offline-esp.json',os.O_RDONLY|FILE_FLAGS,dir_fd=rootfd)
        try:
            regular(marker,1,16384)
            if json.loads(read_fd(marker,16384))!={'format':'PAD2-OFFLINE-ESP-1','identity':identity}:raise ValueError('Offline sandbox identity mismatch')
        finally:os.close(marker)
        lock=os.open('.pad2-update.lock',os.O_RDWR|FILE_FLAGS,dir_fd=rootfd);regular(lock,0,0)
        fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
        result=load('publish-uki-files').publish_files(rootfd,image,expected_sha,installation,release,label,identity,writer,checkpoint,intent=intent,transaction=transaction)
        result['status']='PUBLISHED IN OFFLINE SANDBOX';return result
    finally:
        if lock>=0:os.close(lock)
        os.close(rootfd)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ('root', 'image', 'writer', 'identity'):
        p.add_argument('--' + name, type=Path, required=True)
    for name in ('sha256', 'installation', 'release', 'label'):
        p.add_argument('--' + name, required=True)
    a = p.parse_args()
    result = publish(a.root, a.image, a.sha256, a.installation, a.release, a.label,
                     json.loads(a.identity.read_text()), a.writer)
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()

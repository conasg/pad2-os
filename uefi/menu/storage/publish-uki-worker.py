#!/usr/bin/env python3
"""File publisher for a fixed supervised worker's inherited mounted root.

The descriptor/shape checks are not native authorization. The original owner
must independently bind this mount and acknowledge every publication barrier
through the indexed channel. No offline-marker bypass flag or CLI is provided.
"""
import importlib.util
import os
from pathlib import Path
import re
import stat


def publish(root_descriptor,expected_device,image,expected_sha,installation,release,label,identity,writer,checkpoint,*,intent,transaction):
    if os.geteuid()!=0 or os.getpid()!=2 or os.getppid()!=1:
        raise ValueError('Fixed owned namespace worker required')
    if os.stat('/proc/self/ns/pid').st_ino!=os.stat('/proc/1/ns/pid').st_ino:
        raise ValueError('Private procfs view required')
    if type(root_descriptor)is not int or root_descriptor<3 or type(expected_device)is not int or expected_device<=0:
        raise ValueError('Inherited mounted directory and bound device required')
    if not callable(intent) or not callable(checkpoint) or type(transaction)is not str or not re.fullmatch('[0-9a-f]{32}',transaction):
        raise ValueError('Bound indexed publication channel required')
    before=os.fstat(root_descriptor);flags=os.fstatvfs(root_descriptor).f_flag
    required=os.ST_NOSUID|os.ST_NODEV|os.ST_NOEXEC
    if not stat.S_ISDIR(before.st_mode) or before.st_dev!=expected_device or flags&os.ST_RDONLY or flags&required!=required:
        raise ValueError('Mounted worker root identity or policy differs')
    file=Path(__file__).with_name('publish-uki-files.py');spec=importlib.util.spec_from_file_location('pad2_worker_files',file)
    files=importlib.util.module_from_spec(spec);spec.loader.exec_module(files)
    result=files.publish_files(root_descriptor,image,expected_sha,installation,release,label,identity,writer,checkpoint,intent=intent,transaction=transaction)
    after=os.fstat(root_descriptor)
    if (after.st_dev,after.st_ino)!=(before.st_dev,before.st_ino):raise ValueError('Worker mounted root changed')
    result['status']='FILES PUBLISHED THROUGH OWNED WORKER MOUNT';return result

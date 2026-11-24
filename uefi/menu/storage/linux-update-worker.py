#!/usr/bin/env python3
"""Pinned publication worker for the native namespace supervisor; no CLI use.

The inherited directory is a grant, not a claim of device ownership. Every
publication boundary still requires the creating parent's indexed checkpoint.
"""
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import socket
import stat
import subprocess
import sys


def load(name):
    spec=importlib.util.spec_from_file_location(name.replace('-','_'),Path(os.environ['PAD2_HELPERS'])/(name+'.py'))
    result=importlib.util.module_from_spec(spec);spec.loader.exec_module(result);return result


def main():
    mode,root,session,channel,parent,mounted=sys.argv[1:]
    if mode!='publish' or os.getpid()!=2 or os.getppid()!=1:raise RuntimeError('Owned namespace worker required')
    root=Path(root);config=json.loads((root/'worker.json').read_text());selected=config['selected'];intent=config['intent'];fd=int(mounted)
    if os.stat('/proc/1/ns/pid').st_ino!=os.stat('/proc/self/ns/pid').st_ino or os.stat('/proc/thread-self/ns/mnt').st_ino==config['parent_mount_namespace']:raise RuntimeError('Private process and mount namespaces required')
    for name in os.listdir('/proc/self/fd'):
        try:bound=os.readlink('/proc/self/fd/'+name);info=os.stat('/proc/self/fd/'+name)
        except FileNotFoundError:continue
        if config['journal_root'] in bound or stat.S_ISBLK(info.st_mode):raise RuntimeError('Worker inherited owner authority')
    ch=load('publish-channel');pub=load('publish-uki-worker');endpoint=ch.Endpoint(socket.socket(fileno=int(channel)),int(parent),session)
    client=ch.Client(endpoint,selected['transaction'],timeout=config['timeout']);stage=None
    def arm(request):
        nonlocal stage
        stage=dict(request);return client(request)
    def checkpoint(event):
        if event=='image_verified':client.progress('image_verified',{'image_sha256':selected['image_sha256'],'image_bytes':selected['image_bytes'],'file_flushed':True})
        elif event=='before_publish':client.progress('image_publish_intent',{k:stage[k] for k in ('stage','target','image_sha256')})
        elif event=='directory_flushed':client.progress('image_published' if stage else 'existing_image_verified',dict({k:selected[k] for k in ('target','image_sha256','image_bytes')},directory_flushed=True))
        elif event=='before_registry':client.progress('registry_commit_intent',{'target':selected['target'],'image_sha256':selected['image_sha256'],'old_registry':intent['old_registry']})
        elif event=='registry_committed':
            prefix='/proc/self/fd/'+str(fd)+'/EFI/PAD2/'
            value=json.loads(subprocess.check_output([config['writer'],'--inspect',prefix+'BOOT0.BIN',prefix+'BOOT1.BIN'],pass_fds=(fd,),text=True))
            slot=os.open('EFI/PAD2/BOOT'+str(value['slot'])+'.BIN',os.O_RDONLY|os.O_NOFOLLOW|os.O_CLOEXEC,dir_fd=fd)
            try:raw=os.read(slot,65537)
            finally:os.close(slot)
            if len(raw)!=65536:raise ValueError('Selected registry size differs')
            client.progress('registry_observed',{'registry_generation':value['generation'],'registry_sha256':hashlib.sha256(raw).hexdigest(),'image_sha256':selected['image_sha256']})
    try:
        answer=pub.publish(fd,config['expected_device'],Path(config['image']),selected['image_sha256'],selected['installation'],selected['release'],config['label'],selected['identity'],Path(config['writer']),checkpoint,intent=arm,transaction=selected['transaction'])
        result={'success':True,'publication':answer}
    except (OSError,ValueError) as error:result={'success':False,'error':str(error)}
    # Informational only: the parent independently reads the registry and image
    # and must reap this entire namespace before claiming/restoring the device.
    with (root/'worker-result.json').open('x') as out:json.dump(result,out);out.flush();os.fsync(out.fileno())
    endpoint.close();os.close(int(parent));os.close(fd)


if __name__=='__main__':main()

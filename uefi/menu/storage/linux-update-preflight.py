#!/usr/bin/env python3
"""Read-only enrolled updater/UKI preflight. Never enables writes or unmounts.

The root-owned configuration must be independently approved before running.
This is a readiness report, not publication permission or OS acceptance.
"""
import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import stat
import subprocess
import sys
sys.dont_write_bytecode=True


def load(name):
    spec=importlib.util.spec_from_file_location(name.replace('-','_'),Path(__file__).with_name(name+'.py'))
    module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module);return module


def unique(pairs):
    value={}
    for key,item in pairs:
        if key in value:raise ValueError('Duplicate preflight configuration field')
        value[key]=item
    return value


def inspect(config):
    if set(config)!={'enrollment','helpers','approval'} or os.geteuid()!=0:raise ValueError('Approved root preflight configuration required')
    e,h,a=config['enrollment'],config['helpers'],config['approval'];api=load('linux-update-native');pins=[];owner=None;root=-1
    try:
        for path,digest in h['pins'].items():pins.append(api.pin(path,digest))
        required={h[k] for k in ('native','writer','interpreter','worker','guard','checker')}|{str(Path(__file__).with_name(n+'.py').resolve()) for n in ('linux-update-preflight','linux-update-native','verify-uki','inspect-esp-mounts')}
        if not required<=set(h['pins']):raise ValueError('Incomplete preflight helper manifest')
        image=os.open(a['image'],os.O_RDONLY|os.O_NOFOLLOW|os.O_CLOEXEC)
        try:
            s=os.fstat(image)
            if not stat.S_ISREG(s.st_mode) or s.st_nlink!=1 or s.st_size!=a['image_bytes'] or not 64<=s.st_size<=256*1024*1024:raise ValueError('Approved image binding differs')
            data=os.pread(image,s.st_size+1,0)
        finally:os.close(image)
        if len(data)!=a['image_bytes'] or hashlib.sha256(data).hexdigest()!=a['image_sha256']:raise ValueError('Approved UKI bytes differ')
        uki=load('verify-uki').verify(data,{'.uname':a['release'].encode()});del data
        owner=api.NativeOwner(h['native'],h['native_sha256'],e,h);before=owner.state()
        if before['valid']!=1 or before['readonly']!=1 or before['partition_claim']!=0:raise ValueError('Protected native observer unavailable')
        root=os.open(e['target'],os.O_RDONLY|os.O_DIRECTORY|os.O_NOFOLLOW|os.O_CLOEXEC)
        if os.fstat(root).st_dev!=before['device'] or not os.fstatvfs(root).f_flag&os.ST_RDONLY:raise ValueError('Normal read-only ESP directory differs')
        topology=load('inspect-esp-mounts').audit(Path('/proc/self/mountinfo').read_text(),(os.major(before['device']),os.minor(before['device'])),e['target'])
        if topology['status']!='MOUNT_STATE_MATCH':raise ValueError('Normal mount audit refused: '+str(topology['reasons']))
        prefix='/proc/self/fd/'+str(root)+'/EFI/PAD2/'
        registry=json.loads(subprocess.check_output([h['writer'],'--inspect',prefix+'BOOT0.BIN',prefix+'BOOT1.BIN'],pass_fds=(root,),text=True))
        after=owner.state()
        if after!=before:raise ValueError('Native preflight observation changed')
        return {'status':'READ-ONLY PREFLIGHT PASSED','native':after,'registry':registry,'uki':uki,'approved_image_sha256':a['image_sha256'],'running_release':os.uname().release,'mount':topology,'scope':__doc__,'limits':'No write enablement, publication, kernel/module compatibility approval, activation, trial acceptance or crash recovery.'}
    finally:
        if root>=0:os.close(root)
        if owner:owner.close()
        for fd in pins:os.close(fd)


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--config',type=Path,required=True);a=p.parse_args()
    fd=os.open(a.config,os.O_RDONLY|os.O_NOFOLLOW|os.O_CLOEXEC)
    try:
        s=os.fstat(fd)
        if not stat.S_ISREG(s.st_mode) or s.st_uid!=0 or s.st_nlink!=1 or s.st_mode&0o022 or not 4<=s.st_size<=256*1024:raise ValueError('Untrusted preflight configuration')
        data=os.read(fd,256*1024+1)
        if len(data)!=s.st_size:raise ValueError('Preflight configuration size changed')
    finally:os.close(fd)
    print(json.dumps(inspect(json.loads(data,object_pairs_hook=unique)),indent=2))


if __name__=='__main__':main()

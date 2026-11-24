#!/usr/bin/env python3
"""Pinned VM worker, executed as PID 2 behind the native namespace-init relay."""
import json
import array
import fcntl
import os
from pathlib import Path
import socket
import stat
import sys
import time

HELPERS=Path(os.environ.get('PAD2_HELPERS','/app'))
sys.path.insert(0,str(HELPERS))
import importlib.util


def load(name):
    path=HELPERS/(name+'.py');spec=importlib.util.spec_from_file_location(name.replace('-','_'),path)
    module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module);return module


def probe(ch,mode,root,session,channel,parent):
    sock=socket.socket(fileno=channel);endpoint=ch.Endpoint(sock,parent,session);out={'mode':mode,'success':False}
    payload={'probe':mode}
    frame=lambda value:ch.protocol.canonical({'format':ch.FORMAT,'session':session,'kind':'request','sequence':0,'payload':value})
    if mode=='probe-max':payload={'pad':'x'*(8192-len(frame({'pad':''})))};assert len(frame(payload))==8192
    lock=-1
    try:
        if mode in ('probe-idle','probe-kill-init','probe-descendant'):
            lock=os.open(root/'witness.lock',os.O_CREAT|os.O_RDWR,0o600);fcntl.flock(lock,fcntl.LOCK_EX)
            if mode=='probe-descendant':
                child=os.fork()
                if not child:
                    while True:time.sleep(1)
                os.close(lock);lock=-1
            else:
                (root/'worker-ready').write_text('ready')
                time.sleep(30)
        if mode in ('probe-rights','probe-rights-oversize'):
            lock=os.open(root/'witness.lock',os.O_CREAT|os.O_RDWR,0o600);fcntl.flock(lock,fcntl.LOCK_EX)
            raw=frame(payload) if mode=='probe-rights' else b'x'*8193
            sock.sendmsg([raw],[(socket.SOL_SOCKET,socket.SCM_RIGHTS,array.array('i',[lock]*(1 if mode=='probe-rights' else 253)))])
            os.close(lock);lock=-1
        elif mode=='probe-empty':sock.send(b'')
        elif mode=='probe-oversize':sock.send(b'x'*8193)
        elif mode=='probe-wrong-sender':
            child=os.fork()
            if not child:sock.send(frame(payload));os._exit(0)
            assert os.waitpid(child,0)==(child,0)
        elif mode=='probe-bad-json':sock.send(b'not-json')
        elif mode=='probe-wrong-session':sock.send(frame(payload).replace(session.encode(),b'0'*64))
        elif mode=='probe-wrong-sequence':endpoint.send('request',1,payload,endpoint.deadline(3))
        else:endpoint.send('request',0,payload,endpoint.deadline(3))
        answer=endpoint.receive('ack',0,endpoint.deadline(3));assert answer=={'okay':mode};out['success']=True
    except (OSError,ValueError) as error:out['error']=str(error)
    finally:
        if lock>=0:os.close(lock)
    with (root/'.relay-probe-result.json').open('x') as f:json.dump(out,f);f.flush();os.fsync(f.fileno())
    endpoint.close();os.close(parent)


def main():
    mode,root,session,channel,parent=sys.argv[1:6];root=Path(root);config=json.loads((root/'.relay-worker.json').read_text())
    assert os.getpid()==2 and os.getppid()==1
    assert os.stat('/proc/1/ns/pid').st_ino==os.stat('/proc/self/ns/pid').st_ino
    assert os.stat('/proc/thread-self/ns/mnt').st_ino!=config['parent_mount_namespace']
    for name in os.listdir('/proc/self/fd'):
        try:
            bound=os.readlink('/proc/self/fd/'+name);info=os.stat('/proc/self/fd/'+name)
        except FileNotFoundError:continue
        assert config['journal_root'] not in bound and not stat.S_ISBLK(info.st_mode)
    ch=load('publish-channel');pub=load('publish-uki-offline');test=load('test-phased-publication')
    if config.get('probe'):
        probe(ch,mode,root,session,int(channel),int(parent));return
    mounted=int(sys.argv[6]) if len(sys.argv)>6 else -1
    result,endpoint=test.publish_worker(ch,pub,root,Path(config['image']),Path(config['writer']),config['selected'],config['intent'],mode,config['timeout'],session,socket.socket(fileno=int(channel)),int(parent),mounted if config.get('live') else None,config.get('expected_device'))
    result['namespace_worker']=True
    # Save the observation before closing the channel; init still must prove
    # actual process completion, and the parent inspects registry/image itself.
    with (root/'.relay-result.json').open('x') as f:json.dump(result,f);f.flush();os.fsync(f.fileno())
    endpoint.close();os.close(int(parent))


if __name__=='__main__':main()

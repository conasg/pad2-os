#!/usr/bin/env python3
"""Actual namespace relay framing/ownership faults; no device or journal I/O."""
import array
import fcntl
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import signal
import socket
import time


def load(name):
    spec=importlib.util.spec_from_file_location(name.replace('-','_'),Path('/app')/(name+'.py'))
    m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m);return m


def main():
    assert os.getuid()==0 and Path('/proc/device-tree/model').read_bytes().rstrip(b'\0')==b'linux,dummy-virt'
    ch=load('publish-channel');test=load('test-phased-publication');base=Path('/tmp/relay-faults');base.mkdir()
    modes=('probe-normal','probe-max','probe-descendant','probe-rights','probe-rights-oversize','probe-empty','probe-oversize','probe-wrong-sender','probe-bad-json','probe-wrong-session','probe-wrong-sequence','probe-parent-rights','probe-parent-nonroot','probe-parent-close','probe-idle','probe-kill-init')
    results=[];baseline=len(os.listdir('/proc/self/fd'))
    for mode in modes:
        root=base/mode;root.mkdir();config={'probe':True,'journal_root':'/never-inherit-private-journal','parent_mount_namespace':os.stat('/proc/thread-self/ns/mnt').st_ino}
        (root/'.relay-worker.json').write_text(json.dumps(config));session=hashlib.sha256(mode.encode()).hexdigest()
        parent,child=ch.socket_pair();supervisor=None;endpoint=None;error=None;report=None
        try:
            supervisor=test.NamespaceSupervisor(Path('/app/namespace-relay.so'),child.fileno(),mode,root,session,0.25 if mode=='probe-idle' else 5)
            child.close();endpoint=ch.Endpoint(parent,supervisor.peer(),session)
            supervisor.start()
            if mode=='probe-kill-init':
                deadline=time.monotonic()+5
                while not (root/'worker-ready').exists():assert time.monotonic()<deadline;time.sleep(0.01)
                report=supervisor.finish(terminate=True);assert os.WIFSIGNALED(report['init_status']) and os.WTERMSIG(report['init_status'])==signal.SIGKILL and report['report_valid']==0
            else:
                try:
                    payload=endpoint.receive('request',0,endpoint.deadline(4))
                    assert mode in ('probe-normal','probe-max','probe-descendant','probe-parent-rights','probe-parent-nonroot','probe-parent-close')
                    assert payload==({'pad':'x'*len(payload['pad'])} if mode=='probe-max' else {'probe':mode})
                    if mode=='probe-parent-close':endpoint.close()
                    elif mode in ('probe-parent-rights','probe-parent-nonroot'):
                        raw=ch.protocol.canonical({'format':ch.FORMAT,'session':session,'kind':'ack','sequence':0,'payload':{'okay':mode}})
                        if mode=='probe-parent-rights':
                            fd=os.open(root/'witness.lock',os.O_CREAT|os.O_RDWR,0o600);fcntl.flock(fd,fcntl.LOCK_EX)
                            endpoint.socket.sendmsg([raw],[(socket.SOL_SOCKET,socket.SCM_RIGHTS,array.array('i',[fd]))]);os.close(fd)
                        else:
                            sender=os.fork();assert sender>=0
                            if not sender:os.setgid(65534);os.setuid(65534);endpoint.socket.send(raw);os._exit(0)
                            assert os.waitpid(sender,0)==(sender,0)
                    else:endpoint.send('ack',0,{'okay':mode},endpoint.deadline(3))
                except (OSError,ValueError) as caught:error=str(caught)
                report=supervisor.finish();assert report['init_status']==0 and report['report_valid']==1 and report['worker_valid']==1,report
                if mode=='probe-idle':assert report['reason']==3 and os.WIFSIGNALED(report['worker_status'])
                else:
                    assert report['worker_status']==0,report
                    observation=json.loads((root/'.relay-probe-result.json').read_text());assert observation['success']==(mode in ('probe-normal','probe-max','probe-descendant'))
                if mode in ('probe-rights','probe-rights-oversize','probe-empty','probe-oversize','probe-wrong-sender','probe-parent-rights','probe-parent-nonroot'):assert report['reason']==4,report
                if mode in ('probe-bad-json','probe-wrong-session','probe-wrong-sequence'):assert error is not None and report['requests']==1 and report['acknowledgements']==0
                if mode in ('probe-normal','probe-max','probe-descendant'):assert report['requests']==report['acknowledgements']==1
            if (root/'witness.lock').exists():
                fd=os.open(root/'witness.lock',os.O_RDWR);fcntl.flock(fd,fcntl.LOCK_EX|fcntl.LOCK_NB);os.close(fd)
            results.append({'mode':mode,'native':report,'endpoint_error':error});print('PAD2 RELAY CASE '+mode,flush=True)
        finally:
            if supervisor and supervisor.handle:supervisor.finish(terminate=True)
            if endpoint:endpoint.close()
            else:parent.close()
            child.close()
        assert len(os.listdir('/proc/self/fd'))==baseline
    result={'status':'PASS','count':len(results),'cases':results,'scope':__doc__,'limits':'Trusted-root cooperation; invisible parent authenticated by fixed inherited socket/lifeline construction, not PID zero alone. No native device owner, mount or full updater.'}
    (base/'result.json').write_text(json.dumps(result,indent=2)+'\n');print('PAD2_RELAY_VM_RESULT '+json.dumps(result),flush=True)


if __name__=='__main__':main()

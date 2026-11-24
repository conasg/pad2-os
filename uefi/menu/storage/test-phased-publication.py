#!/usr/bin/env python3
"""Forked publisher through full metadata phase policy; native flags are synthetic."""
import argparse
import ctypes
import errno
import hashlib
import importlib.util
import json
import os
import re
from pathlib import Path
import select
import shutil
import signal
import stat
import subprocess
import traceback


def load(path):
    spec=importlib.util.spec_from_file_location(path.stem.replace('-','_'),path)
    result=importlib.util.module_from_spec(spec);spec.loader.exec_module(result);return result


def close_others(keep):
    for name in os.listdir('/proc/self/fd'):
        fd=int(name)
        if fd>2 and fd not in keep:
            try:os.close(fd)
            except OSError as error:
                if error.errno != errno.EBADF:raise


def publish_worker(ch,pub,root,image,writer,selected,intent,mode,timeout,session,sock,peer,root_descriptor=None,expected_device=None):
    endpoint=ch.Endpoint(sock,peer,session);client=ch.Client(endpoint,selected['transaction'],timeout=timeout);acks=[];request=None
    def registry_evidence():
        prefix=str(root) if root_descriptor is None else '/proc/self/fd/'+str(root_descriptor)
        value=json.loads(subprocess.check_output([str(writer),'--inspect',prefix+'/EFI/PAD2/BOOT0.BIN',prefix+'/EFI/PAD2/BOOT1.BIN'],text=True,pass_fds=() if root_descriptor is None else (root_descriptor,)))
        if root_descriptor is None:raw=(root/('EFI/PAD2/BOOT'+str(value['slot'])+'.BIN')).read_bytes()
        else:
            fd=os.open('EFI/PAD2/BOOT'+str(value['slot'])+'.BIN',os.O_RDONLY|os.O_NOFOLLOW|os.O_CLOEXEC,dir_fd=root_descriptor)
            try:raw=os.read(fd,65537)
            finally:os.close(fd)
        assert len(raw)==65536
        return {'registry_generation':value['generation'],'registry_sha256':hashlib.sha256(raw).hexdigest(),'image_sha256':selected['image_sha256']}
    def stage_intent(value):
        nonlocal request
        request=json.loads(json.dumps(value));answer=client(value);acks.append(answer);return answer
    def checkpoint(event):
        if event=='image_verified':
            if mode=='out-of-order':acks.append(client.progress('registry_commit_intent',{'target':selected['target'],'image_sha256':selected['image_sha256'],'old_registry':intent['old_registry']}))
            else:acks.append(client.progress('image_verified',{'image_sha256':selected['image_sha256'],'image_bytes':selected['image_bytes'],'file_flushed':True}))
            if mode=='late-stage':acks.append(client(request))
        elif event=='before_publish':acks.append(client.progress('image_publish_intent',{k:request[k] for k in ('stage','target','image_sha256')}))
        elif event=='directory_flushed':acks.append(client.progress('image_published' if request else 'existing_image_verified',dict({k:selected[k] for k in ('target','image_sha256','image_bytes')},directory_flushed=True)))
        elif event=='before_registry':acks.append(client.progress('registry_commit_intent',{'target':selected['target'],'image_sha256':selected['image_sha256'],'old_registry':intent['old_registry']}))
        elif event=='registry_committed':acks.append(client.progress('registry_observed',registry_evidence()))
    try:
        if root_descriptor is None:answer=pub.publish(root,image,selected['image_sha256'],'caihong',selected['release'],'Phased Linux',selected['identity'],writer,checkpoint,intent=stage_intent,transaction=selected['transaction'])
        else:
            live=load(Path(__file__).with_name('publish-uki-worker.py'))
            answer=live.publish(root_descriptor,expected_device,image,selected['image_sha256'],'caihong',selected['release'],'Phased Linux',selected['identity'],writer,checkpoint,intent=stage_intent,transaction=selected['transaction'])
        result={'success':True,'publication':answer,'acks':acks}
    except (OSError,ValueError) as error:result={'success':False,'error':str(error),'acks':acks}
    return result,endpoint


class NamespaceSupervisor:
    def __init__(self,library,sock,mode,root,session,timeout):
        self.lib=ctypes.CDLL(str(library));self.handle=None
        self.lib.Pad2VmRelayStart.argtypes=[ctypes.c_int,ctypes.c_char_p,ctypes.c_char_p,ctypes.c_char_p,ctypes.c_uint];self.lib.Pad2VmRelayStart.restype=ctypes.c_void_p
        self.lib.Pad2VmRelayHandle.argtypes=[ctypes.c_void_p];self.lib.Pad2VmRelayHandle.restype=ctypes.c_int
        self.lib.Pad2VmRelayResume.argtypes=[ctypes.c_void_p];self.lib.Pad2VmRelayResume.restype=ctypes.c_int
        self.lib.Pad2VmRelayFinish.argtypes=[ctypes.c_void_p,ctypes.c_int,ctypes.POINTER(ctypes.c_int)];self.lib.Pad2VmRelayFinish.restype=ctypes.c_int
        self.handle=self.lib.Pad2VmRelayStart(sock,mode.encode(),str(root).encode(),session.encode(),int(timeout*1000))
        assert self.handle,'Native VM namespace factory refused'
    def peer(self):return self.lib.Pad2VmRelayHandle(self.handle)
    def start(self):assert self.lib.Pad2VmRelayResume(self.handle),'Owned namespace startup gate refused'
    def finish(self,terminate=False):
        values=(ctypes.c_int*9)();assert self.lib.Pad2VmRelayFinish(self.handle,int(terminate),values),'Native namespace still live/unreaped; retain its handle'
        self.handle=None
        return dict(zip(('init_status','report_valid','worker_valid','worker_status','reason','phase','requests','acknowledgements','system_error'),values))


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--image',type=Path,required=True);p.add_argument('--output',type=Path,required=True)
    p.add_argument('--writer',type=Path);p.add_argument('--writer-sha256');p.add_argument('--publication-root',type=Path)
    modes=('normal','existing','deny-stage','deny-before-publish','deny-after-publish-intent','deny-before-registry','deny-after-registry','out-of-order','late-stage')
    p.add_argument('--release',default='vm-protocol-fixture');p.add_argument('--modes',nargs='+',choices=modes,default=modes)
    p.add_argument('--checkpoint-timeout',type=int,default=5);p.add_argument('--progress',action='store_true');p.add_argument('--namespace-relay',type=Path);a=p.parse_args()
    assert re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9._+-]{0,62}',a.release) and 1<=a.checkpoint_timeout<=60 and len(set(a.modes))==len(a.modes)
    out=a.output.resolve();assert str(out).startswith('/tmp/') and os.getuid()==0 and signal.getsignal(signal.SIGCHLD)==signal.SIG_DFL;out.mkdir(exist_ok=False)
    here=Path(__file__).resolve().parent;ch=load(here/'publish-channel.py');api=ch.phase_api();ix=api.ix;pub=load(here/'publish-uki-offline.py');entries=load(here/'managed-entries.py')
    journal_root=Path('/dev/shm')/(out.name+'-journals');journal_root.mkdir(mode=0o700)
    assert journal_root.stat().st_dev!=out.stat().st_dev
    if a.publication_root:
        assert a.publication_root==Path('/esp') and Path('/proc/device-tree/model').read_bytes().rstrip(b'\0')==b'linux,dummy-virt'
        for suffix,expected in [('serial','PAD2_VFAT_ONLY'),('size','1048576'),('queue/logical_block_size','4096')]:assert Path('/sys/block/vda',suffix).read_text().strip()==expected
        assert a.publication_root.stat().st_dev==os.stat('/dev/vda').st_rdev
    writer=out/'writer'
    if a.writer:
        assert hashlib.sha256(a.writer.read_bytes()).hexdigest()==a.writer_sha256;shutil.copyfile(a.writer,writer);writer.chmod(0o755)
    else:subprocess.run(['clang','-fsanitize=address,undefined','-fno-sanitize-recover=all','-g',str(here/'boot-store-tool.c'),'-o',str(writer)],check=True)
    image=out/'approved.efi';shutil.copyfile(a.image,image);image_sha=hashlib.sha256(image.read_bytes()).hexdigest()
    identity={'partition':16,'start':100000,'size':1000000,'guid':'13583fae-a3f9-57f3-a971-76d7154ed8f5'}
    initial=entries.encode({'timeout':5,'entries':[{'number':0,'label':'Android','kind':'android'},{'number':1,'label':'Accepted Linux','kind':'linux'}]},9)
    results=[];summaries=[]
    for mode in a.modes:
        if a.publication_root:
            subprocess.run(['umount','/esp'],check=True)
            subprocess.run(['mount','-t','vfat','-o','rw,flush,nosuid,nodev,noexec','/dev/vda','/esp'],check=True)
        root=(a.publication_root or out)/mode;(root/'EFI/Linux').mkdir(parents=True);(root/'EFI/PAD2').mkdir()
        (root/'.pad2-offline-esp.json').write_text(json.dumps({'format':'PAD2-OFFLINE-ESP-1','identity':identity}));(root/'.pad2-update.lock').touch()
        (root/'EFI/PAD2/BOOT0.BIN').write_bytes(initial);(root/'EFI/PAD2/BOOT1.BIN').write_bytes(bytes(65536));(root/'EFI/Linux/OLD.BIN').write_bytes(b'accepted sentinel')
        txn=hashlib.sha256(mode.encode()).hexdigest()[:32];selected={'format':ch.protocol.FORMAT,'event':'stage_create','transaction':txn,'target':'caihong-'+a.release+'-'+image_sha[:16]+'.efi','image_sha256':image_sha,'image_bytes':image.stat().st_size,'installation':'caihong','release':a.release,'identity':identity}
        intent={'transaction':txn,'boot_id':ix.boot_id(),'enrollment_sha256':'2'*64,'old_registry':{'generation':9,'sha256':hashlib.sha256(initial).hexdigest()},'publish_selection':selected}
        jr=journal_root/mode;jr.mkdir(mode=0o700)
        for name in ('lease','index','journal'):(jr/name).mkdir(mode=0o700)
        dev=jr.stat().st_dev;lease=ch.journal_module.Journal(jr/'lease','0'*32,dev,root.stat().st_dev,create=True)
        index=ix.ActiveIndex(jr/'index',lease,dev,root.stat().st_dev,initialize=True);index.arm(intent,index.inspect()['snapshot'])
        owner=ch.PublicationOwner.from_lease(lease,jr/'journal',txn,dev,root.stat().st_dev,create_journal=True);owner.journal.append('intent',intent,0,ch.journal_module.ZERO)
        if mode=='existing':shutil.copyfile(image,root/'EFI/Linux'/selected['target'])
        def registry():return json.loads(subprocess.check_output([str(writer),'--inspect',str(root/'EFI/PAD2/BOOT0.BIN'),str(root/'EFI/PAD2/BOOT1.BIN')],text=True))
        def registry_evidence():
            value=registry();raw=(root/('EFI/PAD2/BOOT'+str(value['slot'])+'.BIN')).read_bytes();assert len(raw)==65536
            return {'registry_generation':value['generation'],'registry_sha256':hashlib.sha256(raw).hexdigest(),'image_sha256':image_sha}
        def checked_image(path):
            fd=os.open(path,os.O_RDONLY|os.O_CLOEXEC|os.O_NOFOLLOW|os.O_NONBLOCK)
            try:
                s=os.fstat(fd);assert stat.S_ISREG(s.st_mode) and s.st_nlink==1 and s.st_size==selected['image_bytes']
                data=os.pread(fd,s.st_size+1,0);assert len(data)==s.st_size and hashlib.sha256(data).hexdigest()==image_sha
            finally:os.close(fd)
        def guard(when,event,details,state):
            owner.check();assert index.inspect()['active']['intent']==intent
            if (mode,when,event) in {('deny-stage','before','stage_create_intent'),('deny-before-publish','before','image_publish_intent'),('deny-after-publish-intent','after','image_publish_intent'),('deny-before-registry','before','registry_commit_intent'),('deny-after-registry','after','registry_observed')}:
                raise OSError('controlled runtime refusal: '+mode)
            if event=='stage_create_intent':assert not (root/'EFI/Linux'/details['stage']).exists()
            if event in ('image_verified','image_publish_intent'):
                checked_image(root/'EFI/Linux'/state['view']['stage']['stage']);assert not (root/'EFI/Linux'/selected['target']).exists()
            if event in ('image_published','existing_image_verified','registry_commit_intent','registry_observed'):checked_image(root/'EFI/Linux'/selected['target'])
            if event=='registry_commit_intent':assert registry()['generation']==9
            if event=='registry_observed':assert details['evidence']==registry_evidence() and registry()['generation']==10
        phase=api.PhaseCoordinator(owner,index,guard)
        def record(event,evidence):return phase.record(event,evidence,phase.check()['journal']['snapshot'])
        mount={'mount_namespace':os.stat('/proc/self/ns/mnt').st_ino,'target':str(root)}
        for event,evidence in [('access_enable_intent',{'desired_readonly':False}),('access_enabled',{'partition_readonly':False}),('writable_mount_intent',mount),('writable_mount_ready',dict(mount,writable=True,enrollment_sha256='2'*64))]:record(event,evidence)
        broker,worker=ch.socket_pair();parent_handle=os.pidfd_open(os.getpid());session=hashlib.sha256(('session-'+mode).encode()).hexdigest()
        gate_r=gate_w=report_r=report_w=-1;supervisor=None;native_report=None;child=-1
        if a.namespace_relay:
            config={'selected':selected,'intent':intent,'writer':str(writer),'image':str(image),'timeout':a.checkpoint_timeout,'journal_root':str(journal_root),'parent_mount_namespace':os.stat('/proc/thread-self/ns/mnt').st_ino}
            (root/'.relay-worker.json').write_text(json.dumps(config))
            supervisor=NamespaceSupervisor(a.namespace_relay,worker.fileno(),mode,root,session,a.checkpoint_timeout)
            pidfd=os.dup(supervisor.peer())
        else:
            gate_r,gate_w=os.pipe2(os.O_CLOEXEC);report_r,report_w=os.pipe2(os.O_CLOEXEC);child=os.fork()
            if child==0:
                try:
                    close_others({worker.fileno(),parent_handle,gate_r,report_w});assert os.read(gate_r,1)==b'1';os.close(gate_r)
                    for name in os.listdir('/proc/self/fd'):
                        try:bound=os.readlink('/proc/self/fd/'+name)
                        except FileNotFoundError:continue
                        assert str(journal_root) not in bound
                    result,endpoint=publish_worker(ch,pub,root,image,writer,selected,intent,mode,a.checkpoint_timeout,session,worker,parent_handle)
                    endpoint.close();data=json.dumps(result).encode();assert len(data)<4096 and os.write(report_w,data)==len(data);os.close(report_w);os._exit(0)
                except BaseException:traceback.print_exc();os._exit(99)
            pidfd=os.pidfd_open(child)
        worker.close();os.close(parent_handle)
        for fd in (gate_r,report_w):
            if fd>=0:os.close(fd)
        endpoint=None;failure=None;responses=[];claim=-1
        try:
            endpoint=ch.Endpoint(broker,pidfd,session);server=ch.Server(endpoint,owner,selected,phases=phase,timeout=a.checkpoint_timeout)
            if supervisor:supervisor.start()
            if gate_w>=0:os.write(gate_w,b'1');os.close(gate_w);gate_w=-1
            for _ in range(8):
                try:
                    responses.append(server.serve_once())
                    if a.progress:print('PAD2 PHASE CHECKPOINT '+mode+' '+phase.check()['view']['phase'],flush=True)
                except (OSError,ValueError) as error:failure=str(error);break
                if phase.check()['view']['phase']=='registry_observed':break
            if supervisor:
                native_report=supervisor.finish();assert native_report['init_status']==0 and native_report['report_valid']==1 and native_report['worker_valid']==1 and native_report['worker_status']==0,native_report
                result=json.loads((root/'.relay-result.json').read_text());assert result['namespace_worker']
            else:
                poll=select.poll();poll.register(report_r,select.POLLIN);assert poll.poll(5000)
                raw=os.read(report_r,65536);assert raw;result=json.loads(raw);got,status=os.waitpid(child,0);expected,child=child,-1;assert got==expected and status==0
            endpoint.close()
            assert result['success']==(mode in ('normal','existing'))
            assert (failure is None)==result['success']
            committed=registry()['generation']==10;assert committed==(mode in ('normal','existing','deny-after-registry'))
            assert (root/'EFI/PAD2/BOOT0.BIN').read_bytes()==initial and (root/'EFI/Linux/OLD.BIN').read_bytes()==b'accepted sentinel'
            assert not list((root/'EFI/Linux').glob('.pad2-stage-*'))
            if committed or mode=='deny-before-registry':checked_image(root/'EFI/Linux'/selected['target'])
            else:assert not (root/'EFI/Linux'/selected['target']).exists()
            if mode=='normal':assert result['acks'][0]['journal_sequence']==5 and len(result['acks'])==6
            if mode=='existing':assert len(result['acks'])==3 and phase.check()['view']['stage'] is None
            outcome='committed' if committed else 'not_committed'
            record('cleanup_intent',{'reason':'normal' if result['success'] else 'operation_failed','publication':outcome})
            claim=-1;fat_check=None
            if a.publication_root:
                subprocess.run(['umount','/esp'],check=True)
                claim=os.open('/dev/vda',os.O_RDONLY|os.O_EXCL|os.O_CLOEXEC)
                checked=subprocess.run(['/usr/sbin/fsck.fat','-n','/dev/vda'],capture_output=True,text=True)
                assert checked.returncode==0,checked.stdout+checked.stderr
                fat_check={'returncode':checked.returncode,'output':checked.stdout+checked.stderr}
            record('worker_quiesced',{k:True for k in ('worker_tree_reaped','namespace_handles_closed','writable_mount_absent','exclusive_partition_claim')})
            record('restoration_intent',{'target':'/esp' if a.publication_root else '/boot'})
            if a.publication_root:
                os.close(claim);claim=-1
                subprocess.run(['mount','-t','vfat','-o','ro,nosuid,nodev,noexec','/dev/vda','/esp'],check=True)
                assert os.statvfs('/esp').f_flag&os.ST_RDONLY
            def observe():
                owner.check();value=registry_evidence()
                facts={k:True for k in ('partition_readonly','no_writable_mount','health_verified','readonly_mount_verified')}
                if a.publication_root:facts['partition_readonly']=Path('/sys/block/vda/ro').read_text().strip()=='1'
                return {'boot_id':ix.boot_id(),'enrollment_sha256':'2'*64,'publication':{'outcome':outcome,'registry_generation':value['registry_generation'],'registry_sha256':value['registry_sha256'],'image_sha256':image_sha if committed else None},'restoration':facts}
            observation=observe();receipt=None
            if a.publication_root:
                assert observation['restoration']['partition_readonly'] is False
                try:record('cleanup_verified',{'intent_sha256':ix.sha(intent),'observation':observation})
                except ValueError:pass
                else:raise AssertionError('Unprotected virtual volume was accepted as restored')
                try:index.retire(owner.journal,observe,index.inspect()['snapshot'])
                except ValueError:pass
                else:raise AssertionError('Incomplete native protection retired the active index')
                assert (jr/'index/active.json').is_file()
            else:
                record('cleanup_verified',{'intent_sha256':ix.sha(intent),'observation':observation});receipt=index.retire(owner.journal,observe,index.inspect()['snapshot']);assert index.inspect()['active'] is None
            final=owner.check()
            (out/(mode+'.json')).write_text(json.dumps({'mode':mode,'native_supervisor':native_report,'worker':result,'broker_failure':failure,'responses':responses,'journal':final,'receipt':receipt,'fat_check':fat_check,'readonly_mount':bool(a.publication_root),'completion_blocked_by_unproved_native_protection':bool(a.publication_root),'scope':'Actual offline image/registry/IPC. Raw virtual FAT mode performs clean unmount/claim/check/RO remount but deliberately leaves protection unqualified and refuses retirement. Other native access/restoration facts are synthetic; no live native authority.'},indent=2)+'\n')
        finally:
            if supervisor and supervisor.handle:supervisor.finish(terminate=True)
            if child>0:signal.pidfd_send_signal(pidfd,signal.SIGKILL);os.waitpid(child,0)
            if claim>=0:os.close(claim)
            if endpoint: endpoint.close()
            else:broker.close()
            for fd in (pidfd,report_r,gate_w):
                if fd>=0:os.close(fd)
            index.close();owner.close()
        results.append(mode);summaries.append({'mode':mode,'committed':committed,'last_phase':final['records'][-1]['event'],'journal_records':len(final['records']),'completion_blocked_by_unproved_native_protection':bool(a.publication_root),'active_retained':(jr/'index/active.json').is_file(),'fat_check_returncode':fat_check['returncode'] if fat_check else None})
        print('PAD2 PHASED PUBLICATION CASE '+mode,flush=True)
    (out/'result.json').write_text(json.dumps({'status':'PASS','count':len(results),'cases':results,'summaries':summaries,'scope':__doc__,'raw_virtual_fat':bool(a.publication_root),'namespace_relay':bool(a.namespace_relay),'image_sha256':image_sha,'image_bytes':image.stat().st_size,'release':a.release,'checkpoint_timeout_seconds':a.checkpoint_timeout,'limits':'Publication plus tmpfs journal/index. Namespace mode uses an actual owned init/worker relay and reaps/closes its handles; native access/restoration observations remain synthetic and broader relay fault qualification is separate. Virtual FAT refuses completion without qualified protection. No live native owner integration, physical durability or daily updater.'},indent=2)+'\n')


if __name__=='__main__':main()

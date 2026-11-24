#!/usr/bin/env python3
"""Retained-owner, indexed UKI publication and verified read-only restoration.

No device-selection CLI. The caller supplies independently enrolled identity,
approved image and pinned helpers; packaging/activation remain separate policy.
Serialized trusted root only. A retained active transaction requires recovery,
never an automatic retry of ordinary publication.
"""
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import secrets
import stat
import struct
import subprocess


def load(name):
    spec=importlib.util.spec_from_file_location(name.replace('-','_'),Path(__file__).with_name(name+'.py'))
    result=importlib.util.module_from_spec(spec);spec.loader.exec_module(result);return result


def require(condition,message):
    if not condition:raise ValueError(message)


class LiveUpdater:
    """One transaction, one creating process, one retained native owner."""
    def __init__(self,enrollment,helpers,approval,state_root,worker_root):
        self.e,self.h,self.a=enrollment,helpers,approval
        self.root=Path(state_root);self.work=Path(worker_root);self.fd=-1;self.endpoint=None;self.child=False;self.report=None
        self.ch=load('publish-channel');self.api=self.ch.phase_api();self.ix=self.api.ix
        self.native_api=load('linux-update-native');self.pins=[];self.owner=self.index=self.native=None
        self.failure=None;self.worker_result=None;self.lease=None;self.used=False

    def directory(self,path,*,exclusive=False):
        path=Path(path);require(path.is_absolute() and str(path.resolve())==str(path),'Canonical updater state path required')
        try:path.mkdir(mode=0o700);created=True
        except FileExistsError:
            if exclusive:raise
            created=False
        fd=os.open(path,os.O_RDONLY|os.O_DIRECTORY|os.O_NOFOLLOW|os.O_CLOEXEC)
        try:
            s=os.fstat(fd);require(s.st_uid==0 and not s.st_mode&0o022 and s.st_dev!=self.native.state()['device'],'Untrusted updater state directory')
            os.fsync(fd)
        finally:os.close(fd)
        parent=os.open(path.parent,os.O_RDONLY|os.O_DIRECTORY|os.O_NOFOLLOW|os.O_CLOEXEC)
        try:os.fsync(parent)
        finally:os.close(parent)
        return created

    def check_helpers(self):
        # Pinned bytes and pathname identities are checked again at every
        # permit boundary. This is trusted-root cooperation, not protection
        # against a malicious privileged process rewriting executable memory.
        for path,fd,original,digest in self.pins:
            now=os.stat(path,follow_symlinks=False);held=os.fstat(fd)
            require((now.st_dev,now.st_ino)==(original.st_dev,original.st_ino)==(held.st_dev,held.st_ino),'Pinned helper pathname changed')
            require(held.st_uid==0 and held.st_nlink==1 and not held.st_mode&0o022,'Pinned helper permissions changed')
            h=hashlib.sha256();offset=0
            while data:=os.pread(fd,65536,offset):h.update(data);offset+=len(data)
            require(h.hexdigest()==digest,'Pinned helper content changed')

    def read(self,name,limit):
        fd=os.open(name,os.O_RDONLY|os.O_NOFOLLOW|os.O_CLOEXEC|os.O_NONBLOCK,dir_fd=self.fd)
        try:
            s=os.fstat(fd);require(stat.S_ISREG(s.st_mode) and s.st_nlink==1 and s.st_dev==os.fstat(self.fd).st_dev and s.st_size<=limit,'Unexpected ESP file binding')
            raw=os.pread(fd,limit+1,0);require(len(raw)==s.st_size,'ESP file size changed');return raw
        finally:os.close(fd)

    def registry(self):
        prefix='/proc/self/fd/'+str(self.fd)+'/EFI/PAD2/'
        view=json.loads(subprocess.check_output([self.h['writer'],'--inspect',prefix+'BOOT0.BIN',prefix+'BOOT1.BIN'],pass_fds=(self.fd,),text=True))
        raw=self.read('EFI/PAD2/BOOT'+str(view['slot'])+'.BIN',65536);require(len(raw)==65536,'Registry slot size differs')
        records=[];at=32;end=32+struct.unpack_from('<I',raw,12)[0]
        while at<end:
            require(at+8<=end,'Truncated registry record');kind,number,size=struct.unpack_from('<HHI',raw,at)
            after=at+8+size+(-size)%4;require(after<=end,'Registry record exceeds payload')
            records.append((kind,number,raw[at+8:at+8+size]));at=after
        require(at==end,'Registry record alignment differs')
        return view,raw,records

    def image(self,name):
        raw=self.read('EFI/Linux/'+name,self.selected['image_bytes'])
        require(len(raw)==self.selected['image_bytes'] and hashlib.sha256(raw).hexdigest()==self.selected['image_sha256'],'Published image readback differs')

    def publication(self):
        view,raw,records=self.registry();options=[r for r in records if r[0]==4]
        committed=any(r[2]==self.option for r in options)
        # The updater appends only its approved option. Preserve every old
        # opaque record, old BootOrder prefix, timeout and accepted option.
        require(view['timeout']==self.old_view['timeout'] and view['order'][:len(self.old_view['order'])]==self.old_view['order'],'Existing boot settings changed')
        for old in self.old_records:
            if old[0]!=1:require(old in records,'Existing opaque boot record changed')
        require(self.read('EFI/PAD2/BOOT'+str(self.old_view['slot'])+'.BIN',65536)==self.old_raw,'Accepted registry slot was overwritten')
        if committed:self.image(self.selected['target'])
        else:require(raw==self.old_raw,'Unknown registry change; cannot classify publication')
        return {'outcome':'committed' if committed else 'not_committed','registry_generation':view['generation'],'registry_sha256':hashlib.sha256(raw).hexdigest(),'image_sha256':self.selected['image_sha256'] if committed else None}

    def guard(self,when,event,details,state):
        self.owner.check();self.check_helpers();n=self.native.state()
        if event=='cleanup_intent':return  # An attempt may be recorded despite a failed native binding.
        require(n['valid']==1,'Native storage binding no longer valid')
        if event=='access_enable_intent':require(self.native.callback_operation=='Enable' and n['prepared']==1 and n['initial_health']==1 and n['readonly']==1 and n['partition_claim']==1,'Unverified native write-enable intent')
        elif event=='access_enabled':require(n['enabled']==1 and n['readonly']==0 and n['partition_claim']==1,'Native write access not observed')
        elif event=='writable_mount_intent':
            require(self.native.callback_operation=='ReleaseClaim' and n['mount_phase']==0 and n['partition_claim']==1 and n['readonly']==0,'Unverified claim-release intent')
            require(details['evidence']=={'mount_namespace':n['namespace'],'target':self.e['target']},'Owned mount intent differs')
        elif event in ('worker_quiesced','restoration_intent'):require(n['role']==2 and n['partition_claim']==1 and n['worker_reaped']==1 and self.fd<0,'Worker/mount quiescence not proved')
        elif event=='cleanup_verified':require(self.observation()==details['observation'],'Restoration evidence differs from current native observations')
        else:
            require(n['role']==1 and n['readonly']==0 and n['partition_claim']==0 and n['mount_descriptor']==1 and self.fd>=0,'No original supervised writable mount')
            require(n['mount_phase']==(2 if event=='writable_mount_ready' else 3),'Worker startup phase differs')
            require(os.fstat(self.fd).st_dev==n['device'] and n['namespace']==state['view']['mount']['mount_namespace'],'Mounted directory binding differs')
            if event=='stage_create_intent':
                try:os.stat('EFI/Linux/'+details['stage'],dir_fd=self.fd,follow_symlinks=False)
                except FileNotFoundError:pass
                else:raise ValueError('Staging path already exists')
            if event in ('image_verified','image_publish_intent'):self.image(state['view']['stage']['stage'])
            if event in ('image_published','existing_image_verified','registry_commit_intent','registry_observed'):self.image(self.selected['target'])
            if event=='registry_commit_intent':require(self.registry()[1]==self.old_raw,'Registry changed before commit intent')
            if event=='registry_observed':
                observed=self.publication();require(observed['outcome']=='committed' and details['evidence']=={k:observed[k] for k in ('registry_generation','registry_sha256','image_sha256')},'Registry observation not independently verified')

    def record(self,event,evidence):return self.phase.record(event,evidence,self.phase.check()['journal']['snapshot'])

    def observation(self):
        n=self.native.state();require(n['role']==3 and n['valid']==1 and n['readonly']==1 and n['restored_health']==1 and n['restored_mount']==1 and self.fd<0,'Native restoration incomplete')
        self.fd=os.open(self.e['target'],os.O_RDONLY|os.O_DIRECTORY|os.O_NOFOLLOW|os.O_CLOEXEC)
        try:
            require(os.fstat(self.fd).st_dev==n['device'] and os.fstatvfs(self.fd).f_flag&os.ST_RDONLY,'Restored normal mount differs')
            publication=self.publication()
        finally:os.close(self.fd);self.fd=-1
        return {'boot_id':self.ix.boot_id(),'enrollment_sha256':self.enrollment_sha,'publication':publication,'restoration':{k:True for k in ('partition_readonly','no_writable_mount','health_verified','readonly_mount_verified')}}

    def run(self):
        # Configuration enrollment and approval must precede this method; this
        # API never discovers a device, adopts a PID, or repairs an active index.
        e,h,a=self.e,self.h,self.a
        require(not self.used,'A live updater object cannot be reused');self.used=True
        try:
            for path,digest in h['pins'].items():
                fd=self.native_api.pin(path,digest);self.pins.append((path,fd,os.fstat(fd),digest))
            closure=('linux-update-coordinator','linux-update-native','linux-update-worker','publish-uki-worker','publish-uki-files','publish-channel','publish-intent','update-journal','update-index','update-phases','phase-protocol','managed-entries','verify-uki')
            required={str(Path(__file__).with_name(name+'.py').resolve()) for name in closure}|{h[k] for k in ('writer','native','guard','checker','interpreter','worker')}
            require(required<=set(h['pins']) and str(Path(h['library_directory']).resolve())==str(Path(__file__).resolve().parent),'Incomplete coordinator/helper pins')
            self.check_helpers()
            raw=Path(a['image']).read_bytes();require(len(raw)==a['image_bytes'] and hashlib.sha256(raw).hexdigest()==a['image_sha256'],'Approved source bytes differ')
            load('verify-uki').verify(raw,{'.uname':a['release'].encode()});del raw
            self.native=self.native_api.NativeOwner(h['native'],h['native_sha256'],e,h)
            self.enrollment_sha=self.ix.sha(e);txn=secrets.token_hex(16)
            identity={'partition':e['partition_number'],'start':e['first_lba'],'size':e['block_count'],'guid':e['partition_guid']}
            self.selected={'format':self.ch.protocol.FORMAT,'event':'stage_create','transaction':txn,'target':a['installation']+'-'+a['release']+'-'+a['image_sha256'][:16]+'.efi','image_sha256':a['image_sha256'],'image_bytes':a['image_bytes'],'installation':a['installation'],'release':a['release'],'identity':identity}
            # Generate the exact approved EFI_LOAD_OPTION, then compare it to
            # the actual committed TLV rather than trusting worker generation.
            encoded=load('managed-entries').encode({'entries':[dict(identity,number=0,label=a['label'],kind='efi',path='\\EFI\\Linux\\'+self.selected['target'])]},1)
            at=32;self.option=None
            while at<32+struct.unpack_from('<I',encoded,12)[0]:
                kind,_,size=struct.unpack_from('<HHI',encoded,at)
                if kind==4:self.option=encoded[at+8:at+8+size]
                at+=8+size+(-size)%4
            require(self.option is not None,'Missing approved load option')
            self.fd=os.open(e['target'],os.O_RDONLY|os.O_DIRECTORY|os.O_NOFOLLOW|os.O_CLOEXEC)
            try:self.old_view,self.old_raw,self.old_records=self.registry()
            finally:os.close(self.fd);self.fd=-1
            self.directory(self.root);self.directory(self.work,exclusive=True)
            created={name:self.directory(self.root/name) for name in ('lease','index','journal')}
            dev=self.root.stat().st_dev;esp=self.native.state()['device']
            require(dev!=esp and self.work.stat().st_dev!=esp,'Journal/worker state must be outside the ESP')
            self.lease=self.ch.journal_module.Journal(self.root/'lease','0'*32,dev,esp,create=created['lease'])
            self.index=self.ix.ActiveIndex(self.root/'index',self.lease,dev,esp,initialize=created['index'])
            intent={'transaction':txn,'boot_id':self.ix.boot_id(),'enrollment_sha256':self.enrollment_sha,'old_registry':{'generation':self.old_view['generation'],'sha256':hashlib.sha256(self.old_raw).hexdigest()},'publish_selection':self.selected}
            self.index.arm(intent,self.index.inspect()['snapshot'])
            self.directory(self.root/'journal'/txn,exclusive=True)
            self.owner=self.ch.PublicationOwner.from_lease(self.lease,self.root/'journal'/txn,txn,dev,esp,create_journal=True);self.owner.journal.append('intent',intent,0,self.ch.journal_module.ZERO)
            self.phase=self.api.PhaseCoordinator(self.owner,self.index,self.guard)
            self.native.action('Prepare')
            self.native.armed_action('Enable',lambda:self.record('access_enable_intent',{'desired_readonly':False}) and None)
            self.record('access_enabled',{'partition_readonly':False})
            broker,worker=self.ch.socket_pair();session=secrets.token_hex(32)
            try:self.native.create_worker(worker.fileno(),'publish',self.work,session,60);self.child=True
            finally:worker.close()
            self.endpoint=self.ch.Endpoint(broker,self.native.worker_handle(),session)
            mount={'mount_namespace':self.native.state()['namespace'],'target':e['target']}
            config={'selected':self.selected,'intent':intent,'writer':h['writer'],'image':a['image'],'label':a['label'],'timeout':60,'journal_root':str(self.root),'parent_mount_namespace':os.stat('/proc/thread-self/ns/mnt').st_ino,'expected_device':esp}
            with (self.work/'worker.json').open('x') as out:json.dump(config,out);out.flush();os.fsync(out.fileno())
            self.native.armed_action('ReleaseClaim',lambda:self.record('writable_mount_intent',mount) and None)
            self.native.action('Mount');self.fd=self.native.mounted_root()
            self.record('writable_mount_ready',dict(mount,writable=True,enrollment_sha256=self.enrollment_sha))
            server=self.ch.Server(self.endpoint,self.owner,self.selected,phases=self.phase,timeout=60)
            self.native.action('RunWorker')
            for _ in range(8):
                server.serve_once()
                print('PAD2 LIVE UPDATE '+self.phase.check()['view']['phase'],flush=True)
                if self.phase.check()['view']['phase']=='registry_observed':break
            require(self.phase.check()['view']['phase']=='registry_observed','Worker did not complete registry publication')
        except BaseException as error:
            self.failure=str(error)
            if self.owner is None:
                # No native mutation has started. An armed intent, if any,
                # remains durable and is not silently removed or re-armed.
                if self.index:self.index.close()
                if self.lease:self.lease.close()
                if self.native:self.native.close()
                for _,fd,_,_ in self.pins:os.close(fd)
                self.pins=[];raise
        finally:
            if self.owner is not None:
                try:
                    if self.child:
                        self.report=self.native.finish_worker(terminate=self.failure is not None);self.child=False
                        if self.failure is None:
                            if not (self.report['init_status']==0 and self.report['report_valid']==1 and self.report['worker_valid']==1 and self.report['worker_status']==0):self.failure='Supervised publication worker failed'
                            else:
                                try:
                                    result=(self.work/'worker-result.json').read_bytes();require(len(result)<=65536,'Worker result exceeds bound')
                                    self.worker_result=json.loads(result)
                                    if self.worker_result.get('success') is not True:self.failure='Worker reported a publication/close failure after its final checkpoint'
                                except (OSError,ValueError) as error:self.failure='Worker completion result unavailable: '+str(error)
                    if self.endpoint:self.endpoint.close();self.endpoint=None
                    if self.fd>=0:
                        outcome=self.publication()['outcome'];os.close(self.fd);self.fd=-1
                    else:outcome='unknown'
                    self.record('cleanup_intent',{'reason':'operation_failed' if self.failure else 'normal','publication':outcome})
                finally:
                    # Restoration is attempted even if metadata or publication
                    # observation fails. Never retire the index on that basis.
                    if self.fd>=0:os.close(self.fd);self.fd=-1
                    if self.child:self.report=self.native.finish_worker(terminate=True);self.child=False
                    if self.endpoint:self.endpoint.close();self.endpoint=None
                    self.native.action('CleanupClaim')
                    try:
                        self.record('worker_quiesced',{k:True for k in ('worker_tree_reaped','namespace_handles_closed','writable_mount_absent','exclusive_partition_claim')})
                        self.record('restoration_intent',{'target':e['target']})
                    finally:
                        # A damaged journal cannot prevent the actual native
                        # protection/health/remount attempt. It does prevent a
                        # terminal receipt and leaves explicit recovery work.
                        self.native.action('Restore')
            # Keep native authority alive if restoration cannot be verified;
            # caller must enter recovery, not silently rerun publication.
        observed=self.observation();self.record('cleanup_verified',{'intent_sha256':self.ix.sha(intent),'observation':observed})
        receipt=self.index.retire(self.owner.journal,self.observation,self.index.inspect()['snapshot'])
        result={'status':'PASS' if not self.failure else 'PUBLICATION REFUSED; RESTORED','failure':self.failure,'native':self.native.state(),'supervisor':self.report,'worker':self.worker_result,'observation':observed,'receipt':receipt,'journal':self.owner.check()}
        self.native.close();self.index.close();self.owner.close()
        for _,fd,_,_ in self.pins:os.close(fd)
        self.pins=[];return result

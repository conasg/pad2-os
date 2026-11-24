#!/usr/bin/env python3
"""Indexed phase policy on temporary files; runtime witnesses are synthetic."""
import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch


def load(path):
    spec=importlib.util.spec_from_file_location(path.stem.replace('-','_'),path)
    module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module);return module


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--output',type=Path,required=True);a=p.parse_args()
    out=a.output.resolve();assert str(out).startswith('/tmp/') and os.getuid()==0;out.mkdir(mode=0o700,exist_ok=False)
    here=Path(__file__).resolve().parent;ch=load(here/'publish-channel.py');api=ch.phase_api();ix=api.ix
    fixtures=[];results=[]
    def passed(name):results.append(name);print('PAD2 PHASE CASE '+name,flush=True)
    def refused(call):
        try:call()
        except (OSError,ValueError,TypeError):return
        raise AssertionError('Unexpected phase permission')
    def setup(label,guard=lambda *args:None):
        root=out/label;root.mkdir(mode=0o700)
        for name in ('lease','index','journal'):(root/name).mkdir(mode=0o700)
        dev=root.stat().st_dev;txn=hashlib.sha256(label.encode()).hexdigest()[:32]
        selected={'format':ch.protocol.FORMAT,'event':'stage_create','transaction':txn,'target':'caihong-phase-fixture-'+ '1'*16+'.efi','image_sha256':'1'*64,'image_bytes':4096,'installation':'caihong','release':'phase-fixture','identity':{'partition':16,'start':100000,'size':1000000,'guid':'13583fae-a3f9-57f3-a971-76d7154ed8f5'}}
        intent={'transaction':txn,'boot_id':ix.boot_id(),'enrollment_sha256':'2'*64,'old_registry':{'generation':9,'sha256':'3'*64},'publish_selection':selected}
        lease=ch.journal_module.Journal(root/'lease','0'*32,dev,dev+1,create=True)
        index=ix.ActiveIndex(root/'index',lease,dev,dev+1,initialize=True);index.arm(intent,index.inspect()['snapshot'])
        owner=ch.PublicationOwner.from_lease(lease,root/'journal',txn,dev,dev+1,create_journal=True);owner.journal.append('intent',intent,0,ch.journal_module.ZERO)
        value=SimpleNamespace(root=root,index=index,owner=owner,intent=intent,selected=selected,phase=api.PhaseCoordinator(owner,index,guard));fixtures.append(value);return value
    def stage(f):return dict(f.selected,stage='.pad2-stage-'+f.intent['transaction']+'-'+'a'*24+'.tmp')
    def observed(f):return {'boot_id':ix.boot_id(),'enrollment_sha256':'2'*64,'publication':{'outcome':'committed','registry_generation':10,'registry_sha256':'4'*64,'image_sha256':'1'*64},'restoration':{k:True for k in ('partition_readonly','no_writable_mount','health_verified','readonly_mount_verified')}}
    def steps(f,existing=False):
        mount={'mount_namespace':1234,'target':'/run/pad2-fixture/esp'}
        values=[('access_enable_intent',{'desired_readonly':False}),('access_enabled',{'partition_readonly':False}),('writable_mount_intent',mount),('writable_mount_ready',dict(mount,writable=True,enrollment_sha256='2'*64))]
        image={k:f.selected[k] for k in ('target','image_sha256','image_bytes')};image['directory_flushed']=True
        if existing:values.append(('existing_image_verified',image))
        else:values += [('stage_create_intent',stage(f)),('image_verified',{'image_sha256':'1'*64,'image_bytes':4096,'file_flushed':True}),('image_publish_intent',{k:stage(f)[k] for k in ('stage','target','image_sha256')}),('image_published',image)]
        values += [('registry_commit_intent',{'target':f.selected['target'],'image_sha256':'1'*64,'old_registry':f.intent['old_registry']}),('registry_observed',{'registry_generation':10,'registry_sha256':'4'*64,'image_sha256':'1'*64}),('cleanup_intent',{'reason':'normal','publication':'committed'}),('worker_quiesced',{k:True for k in ('worker_tree_reaped','namespace_handles_closed','writable_mount_absent','exclusive_partition_claim')}),('restoration_intent',{'target':'/boot'}),('cleanup_verified',{'intent_sha256':ix.sha(f.intent),'observation':observed(f)})]
        return values
    def record(f,event,evidence):return f.phase.record(event,evidence,f.phase.check()['journal']['snapshot'])
    def advance(f,n,existing=False):
        for event,e in steps(f,existing)[:n]:record(f,event,e)
    for existing in (False,True):
        calls=[];f=setup('normal-'+str(existing),lambda *args:calls.append(args[:2]))
        # list.append returns None, as required of a successful runtime guard.
        for event,e in steps(f,existing):
            result=record(f,event,e);assert result['durable']
            if event=='stage_create_intent':assert result['record']['sequence']==5
        assert f.phase.check()['view']['phase']=='cleanup_verified' and len(calls)==2*len(steps(f,existing))
        f.index.retire(f.owner.journal,lambda:observed(f),f.index.inspect()['snapshot'])
        refused(f.phase.check)
        passed('complete indexed normal/cleanup/retirement path; existing image '+str(existing))
    for pos,event in [(0,'writable_mount_intent'),(0,'stage_create_intent'),(4,'image_verified'),(5,'image_publish_intent'),(6,'registry_commit_intent'),(8,'worker_quiesced'),(10,'cleanup_verified')]:
        f=setup('out-of-order-'+event);advance(f,pos);before=f.owner.check()['snapshot']
        evidence=next(e for name,e in steps(f) if name==event)
        refused(lambda:record(f,event,evidence));assert f.owner.check()['snapshot']==before and f.phase.recovery_only
        fresh=api.PhaseCoordinator(f.owner,f.index,lambda *args:None);assert fresh.recovery_only
        refused(lambda:fresh.record('access_enable_intent',{'desired_readonly':False},before))
        record(f,'cleanup_intent',{'reason':'operation_failed','publication':'unknown'})
        passed('out-of-order '+event+' denied; owner role remains recovery-only across wrappers')
    f=setup('stage-replay');advance(f,4)
    first=f.phase.stage_intent(stage(f));second=f.phase.stage_intent(stage(f));assert first['record']==second['record'] and second['already_recorded']
    record(f,*steps(f)[5]);refused(lambda:f.phase.stage_intent(stage(f)))
    passed('dynamic stage sequence five, exact-tail replay and refusal after image verification')
    f=setup('changed-stage');advance(f,5);changed=dict(stage(f),stage='.pad2-stage-'+f.intent['transaction']+'-'+'b'*24+'.tmp')
    refused(lambda:f.phase.stage_intent(changed));assert len(f.owner.check()['records'])==6
    passed('changed stage cannot acquire a second acknowledgement')
    for when in ('before','after'):
        f=setup('guard-'+when)
        def guard(at,event,*args):
            if at==when:raise OSError('controlled native/runtime refusal')
        f.phase.guard=guard;refused(lambda:record(f,*steps(f)[0]));n=len(f.owner.check()['records']);assert n==(1 if when=='before' else 2)
        f.phase.guard=lambda *args:None;record(f,'cleanup_intent',{'reason':'operation_failed','publication':'unknown'})
        passed('runtime guard refusal '+when+' append preserves durable effects and withdraws publication')
    for value in (True,False,1,'ok'):
        f=setup('bad-return-'+str(value));f.phase.guard=lambda *args,value=value:value
        refused(lambda:record(f,*steps(f)[0]));assert len(f.owner.check()['records'])==1
    passed('truthy/false return data cannot replace a successful trusted runtime guard')
    f=setup('guard-copy')
    def mutate_copy(when,event,details,state):
        details.clear();state['journal']['snapshot']='f'*64
    f.phase.guard=mutate_copy;record(f,*steps(f)[0]);assert f.phase.check()['view']['phase']=='access_enable_intent'
    passed('guard gets detached data and cannot mutate internal CAS decisions')
    f=setup('guard-journal-mutation')
    def mutate_actual(*args):
        state=f.owner.check();f.owner.journal.append('access_enable_intent',{'boot_id':ix.boot_id(),'evidence':{'desired_readonly':False}},len(state['records']),state['tail'])
    f.phase.guard=mutate_actual;refused(lambda:record(f,*steps(f)[0]));assert len(f.owner.check()['records'])==2
    passed('actual journal mutation during runtime observation invalidates CAS')
    f=setup('active-removed');(f.root/'index/active.json').unlink();refused(lambda:f.phase.stage_intent(stage(f)));assert f.phase.recovery_only
    passed('missing active index withdraws stage permission')
    f=setup('stale-boot');advance(f,4);other='00000000-0000-4000-8000-000000000001'
    # Both policy modules read the actual boot independently; patch both views
    # only for this isolated logical epoch test.
    with patch.object(ix,'boot_id',return_value=other):
        refused(f.phase.check)
    passed('ordinary phase owner refuses a different current boot epoch')
    f=setup('cleanup-no-resume');record(f,'cleanup_intent',{'reason':'operation_failed','publication':'unknown'})
    refused(lambda:record(f,*steps(f)[0]));assert len(f.owner.check()['records'])==2
    passed('cleanup cannot transition back to write enablement')
    for field in ('file_flushed','directory_flushed','writable'):
        f=setup('false-'+field)
        if field=='file_flushed':advance(f,5);event,e=steps(f)[5]
        elif field=='directory_flushed':advance(f,7);event,e=steps(f)[7]
        else:advance(f,3);event,e=steps(f)[3]
        e[field]=1;before=f.owner.check()['snapshot'];refused(lambda:record(f,event,e));assert f.owner.check()['snapshot']==before
        passed('numeric truthy '+field+' is not phase evidence')
    f=setup('reserve');advance(f,4)
    with patch.object(api,'RECOVERY_RESERVE',60):refused(lambda:f.phase.stage_intent(stage(f)))
    record(f,'cleanup_intent',{'reason':'operation_failed','publication':'unknown'})
    passed('forward publication preserves reserved cleanup journal capacity')
    f=setup('protocol');advance(f,5);event,evidence=steps(f)[5];result=record(f,event,evidence)
    pp=ch.phase_protocol();request={'format':pp.FORMAT,'transaction':f.intent['transaction'],'event':event,'evidence':evidence}
    ack=pp.acknowledge(request,result);assert ack['journal_sequence']==6 and pp.validate_ack(request,ack)==ack
    for field,value in [('format','wrong'),('transaction','f'*32),('request_sha256','f'*64),('journal_sequence',True),('journal_sequence',64),('journal_record_sha256','bad'),('durable',False)]:
        bad=dict(ack);bad[field]=value;refused(lambda:pp.validate_ack(request,bad))
    bad=dict(ack,permission=True);refused(lambda:pp.validate_ack(request,bad))
    for event in ('access_enable_intent','writable_mount_ready','cleanup_intent','cleanup_verified'):
        bad=dict(request,event=event);refused(lambda:pp.validate(bad))
    passed('phase acknowledgement binds exact request and journal identity; worker cannot request privileged access/cleanup phases')
    f=setup('recovery-role');advance(f,4);recovery=api.PhaseCoordinator(f.owner,f.index,lambda *args:None,recovery_only=True)
    refused(lambda:recovery.stage_intent(stage(f)));record(f,'cleanup_intent',{'reason':'recovery','publication':'unknown'})
    passed('explicit recovery role permits cleanup but cannot obtain stage permission')
    f=setup('committed-cleanup');advance(f,10)
    record(f,'cleanup_intent',{'reason':'operation_failed','publication':'committed'})
    record(f,'worker_quiesced',{k:True for k in ('worker_tree_reaped','namespace_handles_closed','writable_mount_absent','exclusive_partition_claim')});record(f,'restoration_intent',{'target':'/boot'})
    bad=observed(f);bad['publication']={'outcome':'not_committed','registry_generation':9,'registry_sha256':'3'*64,'image_sha256':None}
    refused(lambda:record(f,'cleanup_verified',{'intent_sha256':ix.sha(f.intent),'observation':bad}))
    passed('cleanup cannot erase an independently observed registry commit')
    f=setup('recovered-commit');advance(f,9)
    record(f,'cleanup_intent',{'reason':'operation_failed','publication':'committed'})
    record(f,'worker_quiesced',{k:True for k in ('worker_tree_reaped','namespace_handles_closed','writable_mount_absent','exclusive_partition_claim')});record(f,'restoration_intent',{'target':'/boot'})
    bad=observed(f);bad['publication']={'outcome':'not_committed','registry_generation':9,'registry_sha256':'3'*64,'image_sha256':None}
    refused(lambda:record(f,'cleanup_verified',{'intent_sha256':ix.sha(f.intent),'observation':bad}))
    passed('commit independently discovered during cleanup remains known without a prior registry-observed callback')
    f=setup('same-boot-reopen');active=f.index.inspect()['active'];assert f.index.armed_in_this_session(active['checksum'])
    f.index.close();f.index=ix.ActiveIndex(f.root/'index',f.owner.lease,f.owner.journal.device,f.owner.journal.device+1)
    assert f.index.inspect()['same_boot'] and not f.index.armed_in_this_session(active['checksum'])
    f.index.arm(f.intent,f.index.inspect()['snapshot'])
    assert not f.index.armed_in_this_session(active['checksum'])
    refused(lambda:api.PhaseCoordinator(f.owner,f.index,lambda *args:None))
    f.phase=api.PhaseCoordinator(f.owner,f.index,lambda *args:None,recovery_only=True)
    refused(lambda:f.phase.stage_intent(stage(f)))
    record(f,'cleanup_intent',{'reason':'recovery','publication':'unknown'})
    passed('same-boot index reopen and identical arm reflush cannot reconstruct live publication authority')
    for f in fixtures:f.index.close();f.owner.close()
    (out/'result.json').write_text(json.dumps({'status':'PASS','count':len(results),'cases':results,'scope':__doc__,'limits':'No native device/mount/write-enablement, physical durability or namespace-supervisor integration; synthetic guard witnesses.'},indent=2)+'\n')


if __name__=='__main__':main()

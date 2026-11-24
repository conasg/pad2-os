#!/usr/bin/env python3
"""Disposable GPT/FAT + ext4 integration, guarded against physical execution."""
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import select
import signal
import time
import copy
import traceback


def load(name):
    path=Path('/app')/(name+'.py');spec=importlib.util.spec_from_file_location(name.replace('-','_'),path)
    result=importlib.util.module_from_spec(spec);spec.loader.exec_module(result);return result


def main():
    assert os.getuid()==0 and Path('/proc/device-tree/model').read_bytes().rstrip(b'\0')==b'linux,dummy-virt'
    disks={p.read_text().strip():p.parent for p in Path('/sys/block').glob('vd*/serial')}
    assert set(disks)=={'PAD2_IDENTITY_ONLY','PAD2_UPDATE_STATE'}
    esp=disks['PAD2_IDENTITY_ONLY'];state=disks['PAD2_UPDATE_STATE'];partition='/dev/'+esp.name+'1';state_node='/dev/'+state.name
    assert (esp/'queue/logical_block_size').read_text().strip()=='4096'
    assert (state/'size').read_text().strip()=='262144'
    run=lambda args:subprocess.run(args,check=True)
    run(['/usr/sbin/mkfs.ext4','-q','-F',state_node]);Path('/state').mkdir();run(['mount','-t','ext4','-o','nosuid,nodev,noexec',state_node,'/state'])
    e=json.loads(Path('/fixture.json').read_text());e={k:v for k,v in e.items() if k in ('disk_guid','partition_guid','block_bytes','last_lba','partition_number','first_lba','block_count')}
    e.update(partition=partition,parent=os.path.realpath(esp),target='/boot')
    hashes=json.loads(Path('/helper-hashes.json').read_text())
    h={'guard':'/mount-guard.py','checker':'/fsck.fat','interpreter':'/usr/bin/python3','worker':'/app/linux-update-worker.py','writer':'/app/writer','native':'/app/native.so','library_directory':'/app','pins':hashes}
    for key in ('guard','checker','interpreter','worker','native'):h[key+'_sha256']=hashes[h[key]]
    profile=json.loads(Path('/approval.json').read_text());image=Path('/app/FIXTURE.EFI');assert hashlib.sha256(image.read_bytes()).hexdigest()==profile['image_sha256']
    a={'image':str(image),'image_bytes':image.stat().st_size,'image_sha256':profile['image_sha256'],'release':profile['release'],'installation':'caihong','label':'Updated Linux'}
    entries=load('managed-entries');api=load('linux-update-coordinator')
    identity={'partition':e['partition_number'],'start':e['first_lba'],'size':e['block_count'],'guid':e['partition_guid']}
    initial=entries.encode({'timeout':5,'entries':[{'number':0,'label':'Android','kind':'android'},dict(identity,number=1,label='Accepted Linux',kind='efi',path='\\EFI\\Linux\\accepted.efi')]},9)
    modes=('normal','repeat','existing','deny-enable','deny-mount-intent','deny-ready','deny-stage','deny-registry','deny-after-registry')
    if profile['full_size']:modes=('normal','repeat')
    results=[]
    for mode in modes:
        if mode!='repeat':
            if results:run(['umount','/boot'])
            run(['blockdev','--setrw',partition]);run(['mkfs.fat','-F','32','-S','4096','-s','1',partition])
            run(['mount','-t','vfat','-o','rw,flush,nosuid,nodev,noexec',partition,'/boot'])
            for p in ('EFI/Linux','EFI/PAD2'):Path('/boot',p).mkdir(parents=True,exist_ok=True)
            Path('/boot/EFI/PAD2/BOOT0.BIN').write_bytes(initial);Path('/boot/EFI/PAD2/BOOT1.BIN').write_bytes(bytes(65536));Path('/boot/EFI/Linux/OLD.BIN').write_bytes(b'accepted sentinel');Path('/boot/EFI/Linux/accepted.efi').write_bytes(image.read_bytes())
            if mode=='existing':Path('/boot/EFI/Linux/caihong-'+a['release']+'-'+a['image_sha256'][:16]+'.efi').write_bytes(image.read_bytes())
            run(['umount','/boot']);run(['blockdev','--setro',partition]);run(['mount','-t','vfat','-o','ro,nosuid,nodev,noexec',partition,'/boot'])
        if mode=='normal' and profile.get('preflight'):
            def disk_hash():
                digest=hashlib.sha256()
                with open(partition,'rb') as disk:
                    while block:=disk.read(1024*1024):digest.update(block)
                return digest.hexdigest()
            before=disk_hash();config={'enrollment':e,'helpers':h,'approval':a}
            Path('/state/preflight-config.json').write_text(json.dumps(config));Path('/state/preflight-config.json').chmod(0o600)
            checked=json.loads(subprocess.check_output(['/usr/bin/python3','-I','/app/linux-update-preflight.py','--config','/state/preflight-config.json'],text=True))
            assert checked['status']=='READ-ONLY PREFLIGHT PASSED';Path('/state/preflight-valid.json').write_text(json.dumps(checked,indent=2)+'\n')
            results.append('preflight-valid')
            preflight=load('linux-update-preflight')
            for bad in ('image','identity','helper'):
                wrong=copy.deepcopy(config)
                if bad=='image':wrong['approval']['image_sha256']='0'*64
                if bad=='identity':wrong['enrollment']['partition_guid']='00000000-0000-0000-0000-000000000001'
                if bad=='helper':wrong['helpers']['pins'][h['writer']]='0'*64
                try:preflight.inspect(wrong)
                except (ValueError,OSError):pass
                else:raise AssertionError('Read-only preflight accepted '+bad)
                results.append('preflight-refuse-'+bad)
            assert disk_hash()==before and os.statvfs('/boot').f_flag&os.ST_RDONLY and (esp/(esp.name+'1')/'ro').read_text().strip()=='1'
            print('PAD2 LIVE UPDATER PREFLIGHT 4 CASES; DISK UNCHANGED',flush=True)
        u=api.LiveUpdater(e,h,a,Path('/state')/('journal-'+('normal' if mode=='repeat' else mode)),Path('/state')/('worker-'+mode));guard=u.guard;injected=[]
        def controlled(when,event,details,state):
            guard(when,event,details,state)
            if (mode,when,event) in {('deny-enable','before','access_enable_intent'),('deny-mount-intent','before','writable_mount_intent'),('deny-ready','before','writable_mount_ready'),('deny-stage','before','stage_create_intent'),('deny-registry','before','registry_commit_intent'),('deny-after-registry','after','registry_observed')}:
                injected.append(event);raise OSError('Controlled parent permit refusal '+mode)
        u.guard=controlled
        answer=u.run();assert answer['status']==('PASS' if mode in ('normal','repeat','existing') else 'PUBLICATION REFUSED; RESTORED'),answer
        assert bool(injected)==mode.startswith('deny-')
        assert answer['observation']['publication']['outcome']==('committed' if mode in ('normal','repeat','existing','deny-after-registry') else 'not_committed')
        assert all(answer['observation']['restoration'].values())
        assert (esp/(esp.name+'1')/'ro').read_text().strip()=='1' and os.statvfs('/boot').f_flag&os.ST_RDONLY
        assert Path('/boot/EFI/Linux/OLD.BIN').read_bytes()==b'accepted sentinel' and Path('/boot/EFI/PAD2/BOOT0.BIN').read_bytes()==initial
        assert Path('/boot/EFI/Linux/accepted.efi').read_bytes()==image.read_bytes()
        assert not list(Path('/boot/EFI/Linux').glob('.pad2-stage-*'))
        assert not Path('/boot/.pad2-offline-esp.json').exists() and not Path('/state', 'journal-'+('normal' if mode=='repeat' else mode),'index/active.json').exists()
        Path('/state',mode+'.json').write_text(json.dumps(answer,indent=2)+'\n');results.append(mode)
        print('PAD2 LIVE UPDATER CASE '+mode,flush=True)
    # The independent outer owner observes/reaps its actual child. Fresh
    # protection never accepts a saved PID, borrowed native context or worker
    # assertion. It deliberately leaves active metadata for explicit recovery.
    native_api=load('linux-update-native')
    for event in (() if profile['full_size'] else ('access_enabled','writable_mount_ready','registry_observed')):
        mode='owner-death-'+event;run(['umount','/boot']);run(['blockdev','--setrw',partition]);run(['mkfs.fat','-F','32','-S','4096','-s','1',partition]);run(['mount','-t','vfat','-o','rw,flush,nosuid,nodev,noexec',partition,'/boot'])
        for p in ('EFI/Linux','EFI/PAD2'):Path('/boot',p).mkdir(parents=True,exist_ok=True)
        Path('/boot/EFI/PAD2/BOOT0.BIN').write_bytes(initial);Path('/boot/EFI/PAD2/BOOT1.BIN').write_bytes(bytes(65536));Path('/boot/EFI/Linux/accepted.efi').write_bytes(image.read_bytes())
        run(['umount','/boot']);run(['blockdev','--setro',partition]);run(['mount','-t','vfat','-o','ro,nosuid,nodev,noexec',partition,'/boot'])
        gate_r,gate_w=os.pipe2(os.O_CLOEXEC);child=os.fork()
        if child==0:
            try:
                os.close(gate_w);assert os.read(gate_r,1)==b'1';os.close(gate_r)
                u=api.LiveUpdater(e,h,a,Path('/state')/('journal-'+mode),Path('/state')/('worker-'+mode));guard=u.guard
                def die(when,current,details,state):
                    guard(when,current,details,state)
                    if when=='after' and current==event:os.kill(os.getpid(),signal.SIGKILL)
                u.guard=die;u.run();os._exit(98)
            except BaseException:traceback.print_exc();os._exit(99)
        os.close(gate_r);pidfd=os.pidfd_open(child);os.write(gate_w,b'1');os.close(gate_w)
        poll=select.poll();poll.register(pidfd,select.POLLIN);assert poll.poll(120000),'Owned coordinator did not reach death checkpoint'
        assert os.waitpid(child,0)==(child,signal.SIGKILL);os.close(pidfd)
        attempts=[];deadline=time.monotonic()+5
        while True:
            guarded=native_api.emergency_protect(h['native'],h['native_sha256'],e);attempts.append(guarded)
            if guarded['action']!=3 or time.monotonic()>=deadline:break
            time.sleep(0.05)
        assert guarded['action']==2 and guarded['identity_verified']==1 and guarded['readonly_observed']==1 and guarded['claim_held']==1,attempts
        root=Path('/state')/('journal-'+mode);assert (root/'index/active.json').is_file() and not list((root/'index').glob('completed-*.json'))
        run(['/fsck.fat','-n',partition]);run(['mount','-t','vfat','-o','ro,nosuid,nodev,noexec',partition,'/boot'])
        view=json.loads(subprocess.check_output(['/app/writer','--inspect','/boot/EFI/PAD2/BOOT0.BIN','/boot/EFI/PAD2/BOOT1.BIN'],text=True))
        assert view['generation']==(10 if event=='registry_observed' else 9)
        assert Path('/boot/EFI/PAD2/BOOT0.BIN').read_bytes()==initial and Path('/boot/EFI/Linux/accepted.efi').read_bytes()==image.read_bytes()
        Path('/state',mode+'.json').write_text(json.dumps({'status':'PASS','event':event,'guard_attempts':attempts,'registry':view,'active_retained':True,'receipt_absent':True,'limits':'Independent VM guardian harness only; protection is not health/normal-mount restoration or completed transaction recovery.'},indent=2)+'\n')
        results.append(mode);print('PAD2 LIVE UPDATER CASE '+mode,flush=True)
    Path('/state/result.json').write_text(json.dumps({'status':'PASS','count':len(results),'cases':results,'scope':__doc__,'image_sha256':a['image_sha256'],'image_bytes':a['image_bytes'],'release':a['release'],'limits':'Native ioctl/namespace/claim/health/RO restoration on disposable virtual GPT/FAT, journals on ext4. Owner-death cases use an independent VM guardian and retain unresolved metadata. Append-only publication; no activation, installed service, power-cut durability or physical qualification.'},indent=2)+'\n')
    print('PAD2_LIVE_UPDATER_RESULT '+Path('/state/result.json').read_text().replace('\n',''),flush=True)
    run(['umount','/boot']);run(['umount','/state'])


if __name__=='__main__':
    try:main()
    except BaseException:traceback.print_exc();raise

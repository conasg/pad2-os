#!/usr/bin/env python3
"""VM-only Linux ESP lifecycle experiment, never a tablet updater.

Requires the fixed dummy-virt board, PAD2_IDENTITY_ONLY serial, exact mirrored
GPT fixture and no networking. It writes only the disposable partition. Existing
production identity/health inspection and publication code are used unchanged.
No automatic repair, package integration, boot selection or physical activation.
"""
import errno,fcntl,hashlib,importlib.util,json,os,stat,struct,subprocess
from pathlib import Path

BLKROSET=0x125d
BLKROGET=0x125e
BLKGETSIZE64=0x80081272
GUID='38acc0a4-fc83-4c7b-a1a0-54abbf683819'
IDENTITY={'partition':1,'start':2048,'size':131072,'guid':GUID}

def module(name):
    spec=importlib.util.spec_from_file_location(name.replace('-','_'),'/app/'+name+'.py')
    result=importlib.util.module_from_spec(spec);spec.loader.exec_module(result);return result

def ro(fd):return struct.unpack('i',fcntl.ioctl(fd,BLKROGET,bytes(4)))[0]
def protect(fd,value):fcntl.ioctl(fd,BLKROSET,struct.pack('i',value));assert ro(fd)==value

def command(args,**kw):return subprocess.run(args,text=True,capture_output=True,check=True,timeout=180,**kw)

class FixtureSession:
    def __init__(self):
        assert os.uname().release=='7.3.0-camerapm'
        assert Path('/proc/device-tree/model').read_bytes().rstrip(b'\0')==b'linux,dummy-virt'
        assert Path('/sys/block/vda/serial').read_text().strip()=='PAD2_IDENTITY_ONLY'
        self.parent=os.open('/dev/vda',os.O_RDONLY|os.O_NOFOLLOW|os.O_CLOEXEC)
        self.part=os.open('/dev/vda1',os.O_RDONLY|os.O_NOFOLLOW|os.O_CLOEXEC)
        self.dev=os.fstat(self.part).st_rdev;self.diskdev=os.fstat(self.parent).st_rdev
        assert stat.S_ISBLK(os.fstat(self.part).st_mode) and stat.S_ISBLK(os.fstat(self.parent).st_mode)
        assert struct.unpack('Q',fcntl.ioctl(self.part,BLKGETSIZE64,bytes(8)))[0]==131072*4096
        assert struct.unpack('Q',fcntl.ioctl(self.parent,BLKGETSIZE64,bytes(8)))[0]==133154*4096
        self.parent_path=os.path.realpath('/sys/class/block/vda');self.part_path=os.path.realpath('/sys/class/block/vda1')
        assert self.part_path.rsplit('/',1)[0]==self.parent_path
        self.sequence=Path(self.parent_path+'/diskseq').read_text()
        self.gpt=(os.pread(self.parent,8*1024*1024,0),os.pread(self.parent,34*4096,133120*4096))
        self.lock=os.open('/run/pad2-lifecycle.lock',os.O_RDWR|os.O_CREAT|os.O_NOFOLLOW|os.O_CLOEXEC,0o600)
        fcntl.flock(self.lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
        self.mounted=False;self.rootfd=None;self.owned_write=False
        self.guardsha=hashlib.sha256(Path('/mount-guard.py').read_bytes()).hexdigest()
        self.checksha=hashlib.sha256(Path('/fsck.fat').read_bytes()).hexdigest()
    def binding(self):
        assert os.fstat(self.part).st_rdev==self.dev and os.fstat(self.parent).st_rdev==self.diskdev
        assert os.path.realpath('/sys/dev/block/%d:%d'%(os.major(self.dev),os.minor(self.dev)))==self.part_path
        assert Path(self.parent_path+'/diskseq').read_text()==self.sequence
        assert Path('/sys/block/vda/serial').read_text().strip()=='PAD2_IDENTITY_ONLY'
        assert (os.pread(self.parent,8*1024*1024,0),os.pread(self.parent,34*4096,133120*4096))==self.gpt
    def health(self):
        self.binding();assert not self.mounted and ro(self.part)==1
        result=command(['/inspect','/dev/vda1',self.parent_path,'4096','133153','1','2048','131072',
                        'c8b012ca-b213-4a5d-96d1-5f80d8bbd4ea',GUID,'--health','/mount-guard.py',self.guardsha,
                        '/fsck.fat',self.checksha,'/boot'])
        assert 'CLEAN_OBSERVED' in result.stdout;self.binding()
    def enable(self):
        self.binding();assert not self.mounted and ro(self.part)==1
        if ro(self.parent)!=0:raise RuntimeError('parent protection forbids access; never clear parent flag')
        self.health();self.owned_write=True;protect(self.part,0)
        assert ro(self.parent)==0;self.binding()
    def mount(self,writable):
        assert not self.mounted
        source='/proc/self/fd/'+str(self.part)
        command(['mount','-t','vfat','-o',('rw' if writable else 'ro')+',nosuid,nodev,noexec,flush',source,'/boot'],pass_fds=(self.part,))
        self.mounted=True;self.rootfd=os.open('/boot',os.O_RDONLY|os.O_DIRECTORY|os.O_NOFOLLOW|os.O_CLOEXEC)
        self.mount_check(writable)
    def mount_check(self,writable):
        self.binding();assert self.mounted and os.fstat(self.rootfd).st_dev==self.dev and os.stat('/boot').st_dev==self.dev
        rows=module('inspect-esp-mounts').parse(Path('/proc/self/mountinfo').read_text())
        aliases=[r for r in rows if tuple(r['device'])==(os.major(self.dev),os.minor(self.dev))]
        assert len(aliases)==1 and aliases[0]['root']=='/' and aliases[0]['target']=='/boot' and aliases[0]['fstype']=='vfat'
        assert not [r for r in rows if r['target'].startswith('/boot/')]
        desired='rw' if writable else 'ro';opposite='ro' if writable else 'rw'
        assert all(desired in aliases[0][key] and opposite not in aliases[0][key] for key in ['mount_options','super_options'])
        assert ro(self.parent)==0 and ro(self.part)==(0 if writable else 1)
    def unmount(self):
        if self.rootfd is not None:os.close(self.rootfd);self.rootfd=None
        command(['umount','/boot']);self.mounted=False
    def restore(self):
        # Do not force block RO underneath a still-writable/busy superblock.
        try:
            if self.mounted:self.unmount()
            if self.owned_write:protect(self.part,1);self.owned_write=False
            self.binding();assert ro(self.part)==1 and ro(self.parent)==0
            self.health()
            return {'protection':'RESTORED','health':'CLEAN_OBSERVED'}
        except Exception as error:
            return {'protection':'NOT_RESTORED','error':str(error),'mounted':self.mounted,'part_ro':ro(self.part),'parent_ro':ro(self.parent)}


def main():
    session=FixtureSession();results=[];pub=module('publish-uki-offline');entries=module('managed-entries')
    initial=entries.encode({'timeout':5,'entries':[{'number':0,'label':'Android','kind':'android'},
                         {'number':1,'label':'Previous Linux','kind':'linux'}]},31)
    item=json.loads(Path('/app/inputs.json').read_text())['fixture']
    # Fixture setup only: establish realistic parent RW / ESP RO baseline.
    protect(session.parent,0);protect(session.part,1)
    session.health()
    other=os.open('/run/pad2-lifecycle.lock',os.O_RDWR|os.O_CLOEXEC)
    try:
        try:fcntl.flock(other,fcntl.LOCK_EX|fcntl.LOCK_NB)
        except BlockingIOError:results.append({'case':'competing-cooperating-writer-refused'})
        else:raise AssertionError('second coordinator lock accepted')
    finally:os.close(other)
    protect(session.parent,1)
    try:
        try:session.enable()
        except RuntimeError as error:assert 'never clear parent' in str(error)
        else:raise AssertionError('parent protection silently removed')
        assert ro(session.parent)==1 and ro(session.part)==1
        results.append({'case':'parent-protection-refused-without-change'})
    finally:protect(session.parent,0) # fixture restores its own test-only toggle
    # Seed separate offline publication sandboxes within disposable partition.
    session.enable();session.mount(True)
    labels=['after-enable','after-mount','published','registry_committed','success','busy-unmount']
    for label in labels:
        root=Path('/boot')/('lifecycle-'+label);(root/'EFI/Linux').mkdir(parents=True);(root/'EFI/PAD2').mkdir()
        (root/'.pad2-offline-esp.json').write_text(json.dumps({'format':'PAD2-OFFLINE-ESP-1','identity':IDENTITY}))
        (root/'.pad2-update.lock').touch();(root/'EFI/PAD2/BOOT0.BIN').write_bytes(initial)
        (root/'EFI/PAD2/BOOT1.BIN').write_bytes(bytes(65536));(root/'EFI/Linux/OLD.BIN').write_bytes(b'previous payload')
    os.fsync(session.rootfd);assert session.restore()['protection']=='RESTORED'
    for label in labels:
        outcome='NOT_ATTEMPTED';held=None;restoration=None
        try:
            session.enable()
            if label=='after-enable':raise OSError(errno.EIO,'controlled after enable')
            session.mount(True)
            if label=='after-mount':raise OSError(errno.EIO,'controlled after mount')
            root=Path('/boot')/('lifecycle-'+label)
            def checkpoint(event):
                nonlocal outcome
                session.mount_check(True)
                if event=='published':outcome='FILE_PUBLISHED'
                if event=='registry_committed':outcome='ENTRY_COMMITTED'
                if event==label:raise OSError(errno.EIO,'controlled '+label)
            answer=pub.publish(root,'/app/'+item['file'],item['sha256'],'caihong',item['release'],'Lifecycle Linux',IDENTITY,'/app/writer',checkpoint)
            assert answer['registry']['generation']==32;outcome='ENTRY_COMMITTED'
            if label=='busy-unmount':held=os.open(root/'EFI/Linux/OLD.BIN',os.O_RDONLY|os.O_CLOEXEC)
        except OSError as error:assert error.errno==errno.EIO,(label,error)
        finally:
            restoration=session.restore()
            if held is not None:
                assert restoration['protection']=='NOT_RESTORED' and restoration['mounted'] and restoration['part_ro']==0
                os.close(held);held=None
                restoration=session.restore();assert restoration['protection']=='RESTORED'
            assert restoration['protection']=='RESTORED',(label,restoration)
        session.mount(False)
        try:
            root=Path('/boot')/('lifecycle-'+label)
            assert (root/'EFI/PAD2/BOOT0.BIN').read_bytes()==initial and (root/'EFI/Linux/OLD.BIN').read_bytes()==b'previous payload'
            record=json.loads(command(['/app/writer','--inspect',str(root/'EFI/PAD2/BOOT0.BIN'),str(root/'EFI/PAD2/BOOT1.BIN')]).stdout)
            assert record['generation']==(32 if outcome=='ENTRY_COMMITTED' else 31)
            assert record['order'][:2]==[0,1] and record['timeout']==5
            images=list((root/'EFI/Linux').glob('*.efi'))
            assert len(images)==(1 if outcome!='NOT_ATTEMPTED' else 0)
            if images:assert hashlib.sha256(images[0].read_bytes()).hexdigest()==item['sha256']
        finally:session.unmount()
        result={'case':label,'publication':outcome,'restoration':restoration,'parent_flag_changed_by_transaction':False}
        results.append(result);print('PAD2 LIFECYCLE CASE '+json.dumps(result),flush=True)
    session.binding();assert ro(session.part)==1 and ro(session.parent)==0
    print('PAD2_LIFECYCLE_RESULT '+json.dumps({'status':'PASS','cases':results,'scope':'VM-only six controlled partition-protection/mount/publication lifecycles plus writer/parent refusal; no physical access, automatic repair, package hook, abrupt power cut or cross-namespace exclusion proof'}),flush=True)

if __name__=='__main__':main()

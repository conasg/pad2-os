#!/usr/bin/env python3
"""VM-only owner-death/protection experiment with unchanged real udev.

Uses a minimal virtual-device rule, not installed UFS rules. The blind case
intentionally sets block RO under a live RW VFAT mount, then the fixture restores
RW before clean unmount. No ESP file payload writes or repair are requested.
"""
import errno,fcntl,importlib.util,json,os,signal,stat,struct,subprocess,sys,time
from pathlib import Path

def run(args,**kw):return subprocess.run(args,text=True,capture_output=True,timeout=30,**kw)
def ro(fd):return struct.unpack('i',fcntl.ioctl(fd,0x125e,bytes(4)))[0]
def protect(fd,value):fcntl.ioctl(fd,0x125d,struct.pack('i',value));assert ro(fd)==value

def mounts(text=None):
    spec=importlib.util.spec_from_file_location('guard','/mount-guard.py');module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
    device=os.stat('/dev/vda1').st_rdev
    return [r for r in module.parse(Path('/proc/self/mountinfo').read_text() if text is None else text) if tuple(r['device'])==(os.major(device),os.minor(device))]

def assert_fixture():
    assert os.uname().release=='7.3.0-camerapm'
    assert Path('/proc/device-tree/model').read_bytes().rstrip(b'\0')==b'linux,dummy-virt'
    assert Path('/sys/block/vda/serial').read_text().strip()=='PAD2_IDENTITY_ONLY'
assert_fixture()

if len(sys.argv)>1 and sys.argv[1]=='event':
    config=json.loads(Path('/run/protection-probe.json').read_text());assert config['mode'] in ['blind','claim']
    fd=os.open('/dev/vda1',os.O_RDONLY|os.O_CLOEXEC|os.O_NOFOLLOW);assert stat.S_ISBLK(os.fstat(fd).st_mode)
    result={'case':config['case'],'mode':config['mode'],'before_ro':ro(fd),'mounts_before':mounts(),'tool_invoked':False}
    claim=None
    try:
        if config['mode']=='claim':
            native=run(['/guard-probe','--event']);assert native.returncode==0,native.stderr
            report=json.loads(native.stdout);result['native_guard']=report
            assert report['identity_verified']==1
            result['action']={1:'ALREADY_PROTECTED_NO_CHANGE',2:'SET_READ_ONLY',3:'DEFERRED_BUSY_NO_CHANGE'}[report['action']]
            result['protection_attempted']=bool(report['mutation_attempted'])
            if report['action']==3:result['claim_errno']=report['system_error']
        else:
            command=run(['/usr/sbin/blockdev','--setro','/dev/vda1']);assert command.returncode==0,command.stderr
            result['tool_invoked']=True;result['protection_attempted']=True;result['action']='SET_READ_ONLY'
        result['after_ro']=ro(fd);result['mounts_after']=mounts()
    finally:
        if claim is not None:os.close(claim)
        os.close(fd)
    with Path('/run/protection-events').open('a') as stream:stream.write(json.dumps(result)+'\n')
    raise SystemExit(0)

# The preceding real-udev suite has exited its daemon. This VM-only rule
# calls this event handler; no installed UFS rule is changed.
Path('/etc/udev/rules.d/99-pad2-witness.rules').write_text('SUBSYSTEM=="block", KERNEL=="vda1", ACTION=="change", RUN+="/usr/bin/python3 /guard-event.py event"\n')
Path('/dev/block').mkdir(exist_ok=True)
for name in ['vda','vda1']:
    device=os.stat('/dev/'+name).st_rdev;alias=Path('/dev/block/%d:%d'%(os.major(device),os.minor(device)))
    if alias.exists():assert os.stat(alias).st_rdev==device
    else:alias.symlink_to('../'+name)
parent=os.open('/dev/vda',os.O_RDONLY|os.O_CLOEXEC);part=os.open('/dev/vda1',os.O_RDONLY|os.O_CLOEXEC)
protect(parent,0);protect(part,1) # Fixture-only live-policy baseline.
env=dict(os.environ,SYSTEMD_LOG_LEVEL='debug',SYSTEMD_LOG_TARGET='console')
daemon=subprocess.Popen(['/usr/lib/systemd/systemd-udevd','--debug','--resolve-names=never'],env=env)
def namespace_mounts(fd):
    value=run(['/usr/bin/nsenter','--mount=/proc/self/fd/'+str(fd),'--','/bin/cat','/proc/self/mountinfo'],pass_fds=(fd,))
    assert value.returncode==0,value.stderr
    return mounts(value.stdout)

def cleanup_namespace(fd):
    if namespace_mounts(fd):
        if ro(part)==1:protect(part,0) # fixture-owned hidden RW mount
        value=run(['/usr/bin/nsenter','--mount=/proc/self/fd/'+str(fd),'--','/bin/umount','/boot'],pass_fds=(fd,))
        assert value.returncode==0,value.stderr
    os.close(fd)

results=[];owner=None;private_ns=None
try:
    deadline=time.monotonic()+10
    while time.monotonic()<deadline:
        assert daemon.poll() is None
        if run(['/usr/bin/udevadm','control','--ping']).returncode==0:break
        time.sleep(.1)
    else:raise AssertionError('udev readiness timeout')
    for label,mode,scenario in [('blind-live-rw','blind','mounted'),('claim-live-rw','claim','mounted'),('claim-unmounted','claim','unmounted'),('claim-normal-ro','claim','normal-ro'),('claim-hidden-rw','claim','private-mounted')]:
        Path('/run/protection-probe.json').write_text(json.dumps({'case':label,'mode':mode}))
        Path('/run/protection-events').unlink(missing_ok=True);Path('/run/probe-owner-ready').unlink(missing_ok=True)
        assert not mounts() and ro(part)==1 and ro(parent)==0
        if scenario=='normal-ro':assert run(['mount','-t','vfat','-o','ro','/dev/vda1','/boot']).returncode==0
        owner=subprocess.Popen(['/death-owner',scenario])
        deadline=time.monotonic()+10
        while not Path('/run/probe-owner-ready').exists() and time.monotonic()<deadline:
            assert owner.poll() is None;time.sleep(.05)
        assert Path('/run/probe-owner-ready').exists() and owner.poll() is None
        private_before=[]
        if scenario=='private-mounted':
            private_ns=os.open('/proc/'+str(owner.pid)+'/ns/mnt',os.O_RDONLY|os.O_CLOEXEC)
            assert os.fstat(private_ns).st_ino!=os.stat('/proc/self/ns/mnt').st_ino
            private_before=namespace_mounts(private_ns)
            assert not mounts() and len(private_before)==1 and 'rw' in private_before[0]['super_options']
        contender=os.open('/dev/vda',os.O_RDONLY|os.O_CLOEXEC)
        try:
            try:fcntl.flock(contender,fcntl.LOCK_SH|fcntl.LOCK_NB)
            except BlockingIOError:pass
            else:raise AssertionError('owner lock absent')
        finally:os.close(contender)
        assert run(['/usr/bin/udevadm','trigger','--action=change','/sys/class/block/vda1']).returncode==0
        time.sleep(1);assert not Path('/run/protection-events').exists(),'rule ran before owner death'
        owner.kill();assert owner.wait(timeout=5)==-signal.SIGKILL;owner=None
        deadline=time.monotonic()+15
        while not Path('/run/protection-events').exists() and time.monotonic()<deadline:time.sleep(.05)
        assert Path('/run/protection-events').exists()
        assert run(['/usr/bin/udevadm','settle','--timeout=5']).returncode==0
        events=[json.loads(x) for x in Path('/run/protection-events').read_text().splitlines()];event=events[0]
        rw=any('rw' in m['super_options'] for m in event['mounts_after'])
        if label=='blind-live-rw':assert event['before_ro']==0 and event['after_ro']==1 and rw and event['tool_invoked']
        if label=='claim-live-rw':assert event['before_ro']==0 and event['after_ro']==0 and rw and event['action']=='DEFERRED_BUSY_NO_CHANGE' and not event['tool_invoked']
        if label=='claim-unmounted':assert event['before_ro']==0 and event['after_ro']==1 and not event['mounts_after'] and event['protection_attempted'] and not event['tool_invoked']
        if label=='claim-normal-ro':assert event['before_ro']==1 and event['after_ro']==1 and not rw and event['action']=='ALREADY_PROTECTED_NO_CHANGE' and not event['tool_invoked']
        hidden_after=[]
        if label=='claim-hidden-rw':
            hidden_after=namespace_mounts(private_ns)
            assert not event['mounts_before'] and not event['mounts_after'] and event['before_ro']==0 and event['after_ro']==0
            assert event['action']=='DEFERRED_BUSY_NO_CHANGE' and not event['tool_invoked']
            assert len(hidden_after)==1 and 'rw' in hidden_after[0]['super_options']
            cleanup_namespace(private_ns);private_ns=None
        # Fixture cleanup: undo the deliberately blind RO bit before flushing a
        # still-RW superblock. The guarded case correctly left it writable.
        if mounts():
            if any('rw' in m['super_options'] for m in mounts()) and ro(part)==1:protect(part,0)
            assert run(['umount','/boot']).returncode==0
        protect(part,1);assert ro(parent)==0
        check=run(['/fsck.fat','-n','/dev/vda1']);assert check.returncode==0,check.stdout+check.stderr
        result={'case':label,'owner_exit':'SIGKILL','events':events,'clean_unmounted_after_fixture_cleanup':True,'checker_exit':check.returncode,'hidden_mount_before_owner_death':private_before,'hidden_mount_after_owner_death':hidden_after}
        results.append(result);print('PAD2 OWNER DEATH CASE '+json.dumps(result),flush=True)
finally:
    if owner is not None and owner.poll() is None:owner.kill();owner.wait(timeout=5)
    if private_ns is not None:cleanup_namespace(private_ns);private_ns=None
    if mounts():
        if any('rw' in m['super_options'] for m in mounts()) and ro(part)==1:protect(part,0)
        assert run(['umount','/boot']).returncode==0
    protect(part,1);protect(parent,1);os.close(part);os.close(parent)
    run(['/usr/bin/udevadm','control','--exit'])
    try:daemon.wait(timeout=5)
    except subprocess.TimeoutExpired:daemon.kill();daemon.wait();raise AssertionError('owned daemon did not exit')
assert daemon.returncode==0
print('PAD2_OWNER_DEATH_RESULT '+json.dumps({'status':'PASS','cases':results,'scope':'Actual udev/SIGKILL with reusable native protection guard; VM rule not installed UFS match; fixture restores flags and mounts'}),flush=True)

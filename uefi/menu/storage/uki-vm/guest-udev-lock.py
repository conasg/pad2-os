#!/usr/bin/env python3
"""Exercise Debian's unchanged udevadm lock in an isolated, protected VM.

No udev daemon, block data writes, write-enable or real-device operation.
The worker event-requeue path is source evidence, not executed by this probe.
"""
import fcntl,json,os,subprocess,sys
from pathlib import Path

def run(args):return subprocess.run(args,text=True,capture_output=True,timeout=30)
def lockcmd(*args):return ['/usr/bin/udevadm','lock','--timeout=0','--device=/dev/vda1','--',*args]
def denied(fd,operation):
    try:fcntl.flock(fd,operation|fcntl.LOCK_NB)
    except BlockingIOError:return
    raise AssertionError('conflicting advisory lock unexpectedly accepted')

assert os.uname().release=='7.3.0-camerapm'
assert Path('/proc/device-tree/model').read_bytes().rstrip(b'\0')==b'linux,dummy-virt'
assert Path('/sys/block/vda/serial').read_text().strip()=='PAD2_IDENTITY_ONLY'
parent=os.path.realpath('/sys/class/block/vda')
identity=['/inspect','/dev/vda1',parent,'4096','133153','1','2048','131072',
          'c8b012ca-b213-4a5d-96d1-5f80d8bbd4ea','38acc0a4-fc83-4c7b-a1a0-54abbf683819']

if len(sys.argv)>1 and sys.argv[1]=='child':
    cases=[];disk=os.open('/dev/vda',os.O_RDONLY|os.O_CLOEXEC)
    try:denied(disk,fcntl.LOCK_SH);cases.append('standard-parent-exclusive-blocks-shared-open')
    finally:os.close(disk)
    part=os.open('/dev/vda1',os.O_RDONLY|os.O_CLOEXEC)
    try:fcntl.flock(part,fcntl.LOCK_SH|fcntl.LOCK_NB);cases.append('partition-advisory-lock-alone-is-not-parent-lock')
    finally:os.close(part)
    nested=run(lockcmd('/usr/bin/python3','-c','print("NESTED_CHILD_MUST_NOT_RUN")'))
    assert nested.returncode!=0 and 'NESTED_CHILD_MUST_NOT_RUN' not in nested.stdout,(nested.stdout,nested.stderr)
    cases.append('second-standard-lock-refuses-without-running-child')
    mounted=run(['mount','-t','vfat','-o','ro','/dev/vda1','/boot']);assert mounted.returncode==0,mounted.stderr
    try:cases.append('parent-advisory-lock-does-not-prevent-owned-readonly-mount')
    finally:assert run(['umount','/boot']).returncode==0
    observed=run(identity);assert observed.returncode==2 and 'identity inspection lock unavailable' in observed.stderr,observed
    cases.append('separate-current-inspector-correctly-conflicts-with-owner')
    print('PAD2_UDEV_LOCK_CHILD '+json.dumps(cases),flush=True);raise SystemExit(0)

# devtmpfs supplies nodes, while a normal udev-managed system also supplies these
# major/minor aliases. Recreate only those two aliases in this disposable guest.
Path('/dev/block').mkdir(exist_ok=True)
for name in ['vda','vda1']:
    device=os.stat('/dev/'+name).st_rdev;alias=Path('/dev/block/%d:%d'%(os.major(device),os.minor(device)))
    assert not alias.exists();alias.symlink_to('../'+name)
printed=run(['/usr/bin/udevadm','lock','--device=/dev/vda1','--print']);assert printed.returncode==0,printed.stderr
assert os.stat(printed.stdout.strip()).st_rdev==os.stat('/dev/vda').st_rdev
result=run(lockcmd('/usr/bin/python3','/health-tests.py','child'));print(result.stdout+result.stderr,flush=True);assert result.returncode==0
line=next(x for x in result.stdout.splitlines() if x.startswith('PAD2_UDEV_LOCK_CHILD '));cases=json.loads(line.split(' ',1)[1]);cases.insert(0,'standard-partition-selection-resolves-parent-disk')
fd=os.open('/dev/vda',os.O_RDONLY|os.O_CLOEXEC)
try:fcntl.flock(fd,fcntl.LOCK_SH|fcntl.LOCK_NB)
finally:os.close(fd)
cases.append('parent-shared-lock-available-after-command-exit')
assert run(identity).returncode==0;cases.append('identity-inspector-works-after-owner-exit')
status=run(lockcmd('/usr/bin/python3','-c','raise SystemExit(23)'));assert status.returncode==23,status;cases.append('standard-command-exit-status-propagates')
print('PAD2_UDEV_LOCK_RESULT '+json.dumps({'status':'PASS','cases':cases,'scope':'Unmodified Debian udevadm257.13 command in protected VM; daemon not running, worker rule/requeue path not executed; no data writes or write-enable'}),flush=True)

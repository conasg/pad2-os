#!/usr/bin/env python3
"""VM-only real udev event/lock experiment on a protected virtual partition.

Runs the unchanged Debian daemon and command with one RAM-only witness rule.
No device protection changes, block data writes, or real-device access.
"""
import json,os,subprocess,sys,time
from pathlib import Path

def run(args):return subprocess.run(args,text=True,capture_output=True,timeout=25)
def witness():return Path('/run/pad2-udev-witness').read_text().splitlines() if Path('/run/pad2-udev-witness').exists() else []
def trigger():
    result=run(['/usr/bin/udevadm','trigger','--action=change','/sys/class/block/vda1']);assert result.returncode==0,result.stderr

def wait_count(count):
    deadline=time.monotonic()+15
    while time.monotonic()<deadline:
        if len(witness())>=count:break
        time.sleep(.05)
    assert len(witness())==count,(count,witness())

assert os.uname().release=='7.3.0-camerapm'
assert Path('/proc/device-tree/model').read_bytes().rstrip(b'\0')==b'linux,dummy-virt'
assert Path('/sys/block/vda/serial').read_text().strip()=='PAD2_IDENTITY_ONLY'
if len(sys.argv)>1 and sys.argv[1]=='locked-child':
    count=len(witness());trigger();time.sleep(1)
    assert len(witness())==count,'udev rule ran while standard parent lock held'
    print('PAD2 UDEV EVENT HELD: witness deferred while exclusive owner active',flush=True)
    raise SystemExit(0)
Path('/dev/block').mkdir(exist_ok=True)
for name in ['vda','vda1']:
    device=os.stat('/dev/'+name).st_rdev;alias=Path('/dev/block/%d:%d'%(os.major(device),os.minor(device)))
    assert not alias.exists();alias.symlink_to('../'+name)
assert not witness()
env=dict(os.environ,SYSTEMD_LOG_LEVEL='debug',SYSTEMD_LOG_TARGET='console')
daemon=subprocess.Popen(['/usr/lib/systemd/systemd-udevd','--debug','--resolve-names=never'],env=env)
cases=[]
try:
    deadline=time.monotonic()+10
    while time.monotonic()<deadline:
        assert daemon.poll() is None,'udev daemon exited during startup'
        if run(['/usr/bin/udevadm','control','--ping']).returncode==0:break
        time.sleep(.1)
    else:raise AssertionError('udev daemon readiness timeout')
    cases.append('unchanged-daemon-control-ready')
    trigger();wait_count(1);cases.append('unlocked-device-event-executes-witness-rule')
    result=run(['/usr/bin/udevadm','lock','--timeout=0','--device=/dev/vda1','--','/usr/bin/python3','/health-tests.py','locked-child'])
    print(result.stdout+result.stderr,flush=True);assert result.returncode==0,result
    cases.append('event-rule-deferred-during-standard-exclusive-owner')
    wait_count(2);assert run(['/usr/bin/udevadm','settle','--timeout=5']).returncode==0
    cases.append('queued-event-executes-after-owner-exit')
    trigger();wait_count(3);assert run(['/usr/bin/udevadm','settle','--timeout=5']).returncode==0
    cases.append('subsequent-events-remain-functional')
    assert len(set(witness()))==3 and all(x.isdecimal() for x in witness())
finally:
    stop=run(['/usr/bin/udevadm','control','--exit'])
    try:daemon.wait(timeout=5)
    except subprocess.TimeoutExpired:daemon.kill();daemon.wait();raise AssertionError('owned udev daemon did not stop')
assert daemon.returncode==0,daemon.returncode
cases.append('owned-daemon-stopped-cleanly')
print('PAD2_UDEV_EVENT_RESULT '+json.dumps({'status':'PASS','cases':cases,'witness_sequences':witness(),'scope':'Real unchanged Debian udev daemon/command on protected VM partition; one RAM-only witness rule; no UFS rules, protection change or block data write'}),flush=True)

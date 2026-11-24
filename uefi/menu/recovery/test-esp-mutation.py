#!/usr/bin/env python3
"""Execute exact production mutation body with harmless command doubles.
Checks fail-stop ordering/readbacks and read-only restoration. No block devices.
"""
from pathlib import Path
import json,os,subprocess,tempfile
source=Path(__file__).with_name('apply-esp-plan.sh').read_text()
helpers=source[source.index('fail() {'):source.index('[ "${1:-}"')]
body=source.split('# BEGIN MUTATION -- tested independently with injected command failures.\n',1)[1]
fake='''#!/usr/bin/env python3
import json,os,sys
from pathlib import Path
r=Path(os.environ['MOCKROOT']);n=Path(sys.argv[0]).name;args=sys.argv[1:];scenario=os.environ['SCENARIO']
phase=(r/'run/pad2-esp-phase').read_text().strip() if (r/'run/pad2-esp-phase').exists() else ''
with (r/'calls').open('a') as f:f.write(json.dumps([phase,n,args])+'\\n')
if n=='blockdev':
 p=r/('ro-linux' if args[-1].endswith('15') else 'ro-disk')
 if args[0]=='--setro':p.write_text('1')
 elif args[0]=='--setrw':p.write_text('0')
 elif args[0]=='--getro':print(p.read_text())
elif n in ('e2fsck','resize2fs'):
 if scenario==phase:sys.exit(1)
elif n=='dumpe2fs':
 print('Filesystem UUID:          '+('bad' if scenario=='bad-uuid' else '9edddcf0-8018-406b-a5f3-a00ce3699675'))
 print('Block count:              '+('28573696' if scenario=='bad-size' else '28409856'))
 print('Block size:               4096')
elif n=='dd':
 if scenario==phase:sys.exit(1)
 dest=next(a[3:] for a in args if a.startswith('of='))
 if not dest.startswith('/dev/') :Path(dest).write_text('readback')
elif n=='sha256sum':
 path=args[0];key='backup' if 'backup' in path else 'primary' if 'primary' in path else 'esp'
 hashes={'backup':'abede6d5c391515da2bf699da0e55fa04a78e9b1dce2ffc3814643b6738daf20','primary':'861e4c8df10a4cc49849635917b3a8786cc2cdd95cf08d5b2b068962bac712e5','esp':'cbe2e0255e1d8b362348cc5a597628179dabfbeedaf75089068dbfda876d92ff'}
 print(('0'*64 if scenario==key+'-readback' else hashes[key])+'  '+path)
'''
cases={'success':3,'FILESYSTEM_PRECHECK':0,'SHRINK_FILESYSTEM':0,'VERIFY_SHRUNK_FILESYSTEM':0,'bad-uuid':0,'bad-size':0,'WRITE_BACKUP_GPT':1,'backup-readback':1,'WRITE_PRIMARY_GPT':2,'primary-readback':2,'WRITE_NEW_ESP':3,'esp-readback':3}
for scenario,writes in cases.items():
 with tempfile.TemporaryDirectory() as td:
  r=Path(td);(r/'run').mkdir();(r/'fake').mkdir()
  (r/'ro-linux').write_text('1');(r/'ro-disk').write_text('1')
  for n in ['blockdev','e2fsck','resize2fs','dumpe2fs','dd','sha256sum','sync']:
   p=r/'fake'/n;p.write_text(fake);p.chmod(0o755)
  # BusyBox standalone ash prefers built-in applets to PATH; explicit shell
  # functions keep these tests confined to harmless command doubles.
  overrides=''.join(n+'() { '+str(r/'fake'/n)+' "$@"; }\n' for n in ['blockdev','dd','sha256sum','sync'])
  script='set -eu\n'+overrides+helpers+body
  script=script.replace('/maintenance/',str(r/'fake')+'/').replace('/run/',str(r/'run')+'/')
  p=r/'operation.sh';p.write_text(script)
  env=dict(os.environ,MOCKROOT=td,SCENARIO=scenario,PATH=str(r/'fake')+':'+os.environ['PATH'])
  shell=[os.environ['TEST_BUSYBOX'],'sh'] if 'TEST_BUSYBOX' in os.environ else ['/bin/sh']
  result=subprocess.run(shell+[str(p)],env=env,capture_output=True,text=True)
  assert (result.returncode==0)==(scenario=='success'),(scenario,result.stdout,result.stderr)
  calls=[json.loads(x) for x in (r/'calls').read_text().splitlines()]
  actual=[c[0] for c in calls if c[1]=='dd' and 'of=/dev/sda' in c[2]]
  assert actual==['WRITE_BACKUP_GPT','WRITE_PRIMARY_GPT','WRITE_NEW_ESP'][:writes],(scenario,actual)
  assert (r/'ro-linux').read_text()==(r/'ro-disk').read_text()=='1'
print('PASS: 12 mutation-path cases, injected failures stop subsequent writes; both target read-only flags restored')

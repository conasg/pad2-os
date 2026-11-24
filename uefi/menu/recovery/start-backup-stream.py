#!/usr/bin/env python3
"""Start one read-only recovery source stream after checksum and guard checks."""
import argparse,json,subprocess,sys,time
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--evidence-dir',type=Path,required=True);p.add_argument('--compressed',action='store_true');a=p.parse_args();out=a.evidence_dir.resolve()
result=json.loads((out/'source-checksum.json').read_text())
assert result['status']==0 and result['source']=='/dev/sda15' and result['bytes']==117038886912
sha=result['sha256'];assert len(sha)==64 and all(c in '0123456789abcdef' for c in sha)
log=out/('backup-compressed-start.txt' if a.compressed else 'backup-stream-start.txt')
if log.exists():raise SystemExit('Stream start evidence already exists; inspect before any retry')
command='''test -f /run/pad2-recovery-ready &&
test "$(cat /run/pad2-source.status)" = 0 &&
test "$(cut -d ' ' -f 1 /run/pad2-source.sha256)" = SHA &&
test "$(blockdev --getro /dev/sda)" = 1 &&
test "$(blockdev --getro /dev/sda15)" = 1 &&
test "$(blockdev --getsize64 /dev/sda15)" = 117038886912 &&
! grep -q '/dev/sd' /proc/mounts &&
{ trap '' HUP; sh -c 'nc -l -p 19001 < /dev/sda15; echo $? > /run/pad2-backup-source.status' </dev/null >/run/pad2-backup-source.log 2>&1 &
echo BACKUP_STREAM_LAUNCHED; }'''.replace('SHA',sha)
# One line avoids interactive continuation prompts while preserving background syntax.
command=command.replace('\n',' ')
if a.compressed:
 command=command.replace('nc -l -p 19001 < /dev/sda15', 'gzip -1 < /dev/sda15 | nc -l -p 19004').replace('pad2-backup-source','pad2-backup-compressed-source')
r=subprocess.run([sys.executable,str(Path(__file__).with_name('usb-shell.py')),'--command',command,'--log',str(log)],capture_output=True,text=True,check=True)
s=log.read_text(errors='replace').replace('\r','')
if '\nBACKUP_STREAM_LAUNCHED\n' not in s:raise SystemExit('Source preflight failed; inspect '+str(log))
time.sleep(1)
print('Read-only source stream launched; no receiver started by this script.')

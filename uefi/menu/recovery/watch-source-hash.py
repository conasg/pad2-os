#!/usr/bin/env python3
import json,re,subprocess,sys,time
from pathlib import Path
here=Path(__file__).resolve().parent
out=Path(sys.argv[1]).resolve()
for i in range(80):
 log=out/f'hash-poll-{i:03}.txt'
 cmd='printf "\\nHASH_STATUS\\n"; cat /run/pad2-source.status 2>/dev/null; printf "\\nHASH_DIGEST\\n"; cat /run/pad2-source.sha256 2>/dev/null; for p in $(pidof sha256sum); do cat /proc/$p/io; done'
 r=subprocess.run([sys.executable,str(here/'usb-shell.py'),'--command',cmd,'--log',str(log)],capture_output=True,text=True,timeout=15)
 if r.returncode:raise SystemExit(r.stderr)
 s=log.read_text(errors='replace').replace('\r','')
 done=re.search(r'\nHASH_STATUS\n(\d+)\n',s)
 if done:
  if done[1]!='0':raise SystemExit('Source checksum failed: '+done[1])
  digest=re.search(r'\n([0-9a-f]{64})  /dev/sda15\n',s)
  if not digest:raise SystemExit('Missing source digest')
  result={'source':'/dev/sda15','bytes':117038886912,'sha256':digest[1],'status':0}
  (out/'source-checksum.json').write_text(json.dumps(result,indent=2)+'\n')
  print(json.dumps(result),flush=True);break
 read=re.search(r'\nrchar: (\d+)',s)
 if not read:raise SystemExit('Checksum process missing; do not restart automatically')
 print('Source checksum: %.1f / 117.0 GB'%(int(read[1])/1e9),flush=True)
 time.sleep(30)
else:raise SystemExit('Checksum still running beyond monitor window')

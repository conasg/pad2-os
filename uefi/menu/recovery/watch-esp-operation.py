#!/usr/bin/env python3
"""Monitor an already launched operation. Never starts or retries writes."""
from pathlib import Path
import json,re,subprocess,sys,time
out=Path(sys.argv[1]).resolve();helper=Path(__file__).with_name('usb-shell.py');last=None
for i in range(90):
 log=out/f'operation-poll-{i:03}.txt'
 cmd='printf "\\nOP_STATUS\\n"; cat /run/pad2-esp-operation.status 2>/dev/null; printf "\\nOP_PHASE\\n"; cat /run/pad2-esp-phase 2>/dev/null; printf "\\nOP_LOG\\n"; cat /run/pad2-esp-operation.log 2>/dev/null'
 r=subprocess.run([sys.executable,str(helper),'--command',cmd,'--log',str(log)],capture_output=True,text=True,timeout=15)
 if r.returncode:raise SystemExit('Monitoring connection failed; do not retry operation: '+r.stderr)
 text=log.read_text(errors='replace').replace('\r','')
 phase=re.search(r'\nOP_PHASE\n([^\n]+)',text)
 if phase and phase[1]!=last:last=phase[1];print('Phase: '+last,flush=True)
 status=re.search(r'\nOP_STATUS\n(\d+)\n',text)
 if status:
  result={'exitStatus':int(status[1]),'lastPhase':last,'log':str(log)}
  (out/'operation-result.json').write_text(json.dumps(result,indent=2)+'\n')
  print(json.dumps(result),flush=True)
  if status[1]!='0' or last!='ESP_OPERATION_COMPLETE':raise SystemExit('Operation stopped; inspect before any further writes')
  break
 time.sleep(5)
else:raise SystemExit('Monitor window exceeded; do not retry operation')

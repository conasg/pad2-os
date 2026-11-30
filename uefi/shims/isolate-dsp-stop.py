"""Remove competing native lifecycle owners only in DSP-stop RAM research builds."""
from pathlib import Path
import re,json,hashlib
REMOVED=('Smp2pDxe','SSRDxe')
def isolate(text):
 lines=text.splitlines(keepends=True);removed=[]
 for driver in REMOVED:
  pattern=re.compile(r'^\s*INF\s+Binaries/caihong/QcomPkg/Drivers/'+driver+'/'+driver+r'\.inf\s*$')
  hits=[i for i,line in enumerate(lines) if pattern.fullmatch(line.rstrip('\r\n'))]
  if len(hits)!=1:raise ValueError(f'Expected exactly one dispatched {driver}, found {len(hits)}')
  i=hits[0];removed.append(lines[i].strip());lines[i]=''
 result=''.join(lines)
 if any(d in result for d in REMOVED):raise ValueError('Unexpected remaining competing-owner reference')
 return result,removed
if __name__=='__main__':
 import argparse
 p=argparse.ArgumentParser();p.add_argument('--work',type=Path,required=True);p.add_argument('--report',type=Path,required=True);a=p.parse_args();rows=[]
 for name in ('DXE.inc','APRIORI.inc'):
  f=a.work/'Platforms/OnePlus/caihongPkg/Include'/name;before=f.read_text();after,removed=isolate(before);f.write_text(after)
  rows.append({'file':str(f.relative_to(a.work)),'beforeSHA256':hashlib.sha256(before.encode()).hexdigest(),'afterSHA256':hashlib.sha256(after.encode()).hexdigest(),'removed':removed})
 a.report.write_text(json.dumps({'scope':'RAM DSP-stop candidate only; no changes to installed image or other native drivers','files':rows},indent=2)+'\n')

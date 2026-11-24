#!/usr/bin/env python3
"""Copy readable Android module references; never root, reboot, push or write.
Prepare offline; run only when the owner has made the connected tablet available.
Unreadable modules remain unknown. No attempt is made to bypass SELinux.
"""
import argparse,hashlib,json,shutil,subprocess
from pathlib import Path
MODULES=('oplus_chg_v2.ko','pinctrl-msm.ko','pinctrl-pineapple.ko',
         'qpnp-power-on.ko','qcom-pon.ko','qcom-reboot-reason.ko',
         'qcom-dload-mode.ko','dwc3-msm.ko','pmic-pon-log.ko')
ROOTS=('/vendor/lib/modules','/vendor_dlkm/lib/modules','/lib/modules')
PROPS=('sys.boot_completed','ro.bootmode','ro.boot.slot_suffix','ro.build.fingerprint')
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--serial',default='73cc8f14');p.add_argument('--output',type=Path,required=True);a=p.parse_args()
 if a.output.exists():p.error('output exists; refusing to overwrite evidence')
 adb=shutil.which('adb')
 if not adb:p.error('adb unavailable')
 def call(args):return subprocess.run([adb,'-s',a.serial,*args],text=True,capture_output=True,timeout=30)
 state=call(['get-state'])
 if state.returncode or state.stdout.strip()!='device':p.error('tablet is not available through Android adb')
 def snapshot():
  out={}
  for prop in PROPS:
   r=call(['shell','getprop',prop]);out[prop]={'status':r.returncode,'value':r.stdout.strip(),'error':r.stderr.strip()}
  r=call(['shell','cat','/proc/sys/kernel/random/boot_id']);out['boot_id']={'status':r.returncode,'value':r.stdout.strip(),'error':r.stderr.strip()}
  return out
 before=snapshot()
 if before['sys.boot_completed']['value']!='1' or before['ro.boot.slot_suffix']['value']!='_b' or before['ro.bootmode']['value'] not in ('normal',''):
  p.error('expected healthy normal Android on slot B; no state changes attempted')
 a.output.mkdir(parents=True);rows=[]
 for name in MODULES:
  row={'module':name,'readable':False,'attempts':[]}
  for i,root in enumerate(ROOTS):
   source=root+'/'+name;dest=a.output/(name+'.attempt-'+str(i))
   r=call(['pull',source,str(dest)])
   row['attempts'].append({'source':source,'status':r.returncode,'output':r.stdout.strip(),'error':r.stderr.strip()})
   if not r.returncode and dest.is_file():
    blob=dest.read_bytes()
    if blob[:6]!=b'\x7fELF\x02\x01':raise RuntimeError('unexpected module format; preserve partial evidence')
    final=a.output/name;dest.rename(final);row.update(readable=True,source=source,bytes=len(blob),sha256=hashlib.sha256(blob).hexdigest());break
  rows.append(row)
 for label,args in [('uname',['shell','uname','-a']),('modules',['shell','cat','/proc/modules'])]:
  r=call(args);(a.output/(label+'.txt')).write_text(r.stdout);(a.output/(label+'-status.json')).write_text(json.dumps({'status':r.returncode,'error':r.stderr.strip()},indent=2)+'\n')
 after=snapshot();stable=all(before[k]['status']==after[k]['status']==0 and before[k]['value']==after[k]['value'] for k in (*PROPS,'boot_id'))
 report={'status':'READ-ONLY CAPTURE COMPLETE' if stable else 'CAPTURE INCOMPLETE OR BOOT IDENTITY UNPROVEN','serial':a.serial,'before':before,'after':after,'sameBootIdentityVerified':stable,'modules':rows,'deviceWrites':False,'rootRequested':False,'rebootRequested':False,'limits':'Readable module files are reference evidence, not proof that every file is the loaded instance; correlate with modules.txt. Missing files remain unknown.'}
 (a.output/'manifest.json').write_text(json.dumps(report,indent=2)+'\n');print(report['status']);print('Readable module files:',sum(r['readable'] for r in rows),'of',len(rows))
if __name__=='__main__':main()

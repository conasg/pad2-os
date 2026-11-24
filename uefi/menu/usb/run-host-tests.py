#!/usr/bin/env python3
"""Run the USB candidate's host fixtures with address/undefined sanitizers."""
import argparse,hashlib,json,subprocess
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--headers',type=Path,required=True);p.add_argument('--assets',type=Path,required=True);p.add_argument('--output',type=Path,required=True);p.add_argument('--case',action='append',help='run only these named fixture cases');a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True)
here=Path(__file__).resolve().parent;results=[]
cases=[(source,[],source.stem) for source in sorted(here.glob('test*.c'))]
cases.append((here/'test-usb-shutdown.c',['-DPAD2_ANDROID_ROLE_SHUTDOWN=1'],'test-usb-shutdown-android-role'))
cases.append((here/'test-usb-shutdown.c',['-DPAD2_ANDROID_ROLE_SHUTDOWN=1','-DPAD2_SHUTDOWN_STATE_AUDIT=1'],'test-usb-shutdown-state-capture'))
if a.case:
 unknown=set(a.case)-{name for _,_,name in cases}
 if unknown:p.error('unknown fixture cases: '+', '.join(sorted(unknown)))
 cases=[case for case in cases if case[2] in a.case]
for source,defines,name in cases:
 output=a.output/name
 cmd=['clang',*defines,'-std=c11','-fshort-wchar','-fms-extensions','-Wno-pragma-pack','-Wall','-Wextra','-Werror','-Wno-logical-op-parentheses','-fsanitize=address,undefined','-g','-I'+str(a.headers),'-I'+str(a.headers/'X64'),'-I'+str(here),'-I'+str(a.assets),'-I'+str(here.parent/'shutdown'),str(source),'-o',str(output)]
 subprocess.run(cmd,check=True);r=subprocess.run([str(output)],text=True,capture_output=True);print(r.stdout.strip(),flush=True)
 if r.returncode:
  print(r.stderr,flush=True);r.check_returncode()
 results.append({'case':name,'defines':defines,'source':source.name,'sourceSHA256':hashlib.sha256(source.read_bytes()).hexdigest(),'status':'PASS','result':r.stdout.strip()})
(a.output/'result.json').write_text(json.dumps({'status':'PASS','sanitizers':['address','undefined'],'tests':results},indent=2)+'\n')

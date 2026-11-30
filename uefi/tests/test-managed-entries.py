#!/usr/bin/env python3
"""Host filesystem tests of the production generator and C snapshot writer."""
import argparse,copy,fcntl,importlib.util,json,subprocess
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--output-dir',type=Path,required=True);a=p.parse_args()
out=a.output_dir;out.mkdir(parents=True,exist_ok=False);uefi=Path(__file__).resolve().parent.parent
spec=importlib.util.spec_from_file_location('entries',uefi/'boot/managed-entries.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
config={'timeout':5,'entries':[{'number':0,'label':'Android','kind':'android'},{'number':1,'label':'Linux','kind':'linux'}]}
source=out/'input';source.write_bytes(m.encode(config,1))
exe=out/'writer';subprocess.run(['clang','-fsanitize=address,undefined',str(uefi/'src/storage/boot-store-tool.c'),'-o',str(exe)],check=True)
def run(*args,ok=True):
 r=subprocess.run([str(exe),*map(str,args)],capture_output=True,text=True)
 assert (r.returncode==0)==ok,(args,r.stdout,r.stderr)
 return json.loads(r.stdout) if ok else None
s0=out/'slot0';s1=out/'slot1';s0.write_bytes(bytes(65536));s1.write_bytes(bytes(65536))
run('--inspect',s0,s1,ok=False);run('--commit',s0,s1,source,ok=False)
assert run('--commit',s0,s1,source,'--initialize')=={'slot':0,'generation':1,'timeout':5,'order':[0,1]}
old=s0.read_bytes();assert run('--commit',s0,s1,source)['generation']==2;assert old==s0.read_bytes()
with s0.open('rb') as f:
 fcntl.flock(f,fcntl.LOCK_EX|fcntl.LOCK_NB);run('--commit',s0,s1,source,ok=False)
link=out/'symlink';link.symlink_to(s0.resolve());run('--commit',link,s1,source,ok=False)
run('--commit',s0,s0,source,ok=False)
corrupt=bytearray(s1.read_bytes());corrupt[10]^=1;s1.write_bytes(corrupt)
assert run('--inspect',s0,s1)['generation']==1
for mutation in [lambda c:c.update(timeout=61),lambda c:c.update(bootnext=1),lambda c:c['entries'].append(c['entries'][0]),lambda c:c['entries'][0].update(number=True),lambda c:c['entries'][0].update(command='ignored')]:
 bad=copy.deepcopy(config);mutation(bad)
 try:m.encode(bad,1)
 except (ValueError,UnicodeError):pass
 else:raise AssertionError('accepted invalid config')
print('PASS: generator validation; actual file commit/readback, initialization refusal, inactive-slot preservation, generations, writer lock, symlink/alias refusal and corrupt-slot recovery')

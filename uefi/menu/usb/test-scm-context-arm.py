#!/usr/bin/env python3
"""Execute the compiled CPU/GIC capture, modeling only non-destructive MRS reads.
Proves EL/SRE gating and packing; does not predict live interrupt values.
"""
import argparse,json,struct,hashlib
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('directory',type=Path);a=p.parse_args();m=json.loads((a.directory/'manifest.json').read_text());b=(a.directory/'ScmDxeCompat.stop-observer.efi').read_bytes();assert hashlib.sha256(b).hexdigest()==m['outputSHA256'];start=m['symbols']['scm_stop_observer_context'];cases=[]
# These sites are independently disassembled/audited in context-read-audit.json.
reads={0:('daif',0),4:('el',1),24:('sre1',2),36:('sre2',2),44:('pmr',3),48:('pending',4),52:('enabled',5)}
for base in (0x40000000,0x140000000):
 for el,sre,daif,pmr,pending,enabled in [(4,1,0x40,0xff,1023,1),(4,1,0x3c0,0x80,30,0),(4,0,0,255,27,1),(8,1,0x80,0,29,1),(8,0,0x3c0,255,1,1),(12,1,0x3c0,255,1,1),(0,1,0x40,255,1,1),(4,0xffffffffffffffff,0xffffffffffffffff,0xffffffffffffffff,0xffffffffffffffff,0xffffffffffffffff)]:
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,b);seen=[];v=[daif,el,sre,pmr,pending,enabled]
  def hook(uc,pc,size,data):
   at=pc-base-start
   if at in reads:
    name,index=reads[at];word=struct.unpack('<I',u.mem_read(pc,4))[0];assert word&0xfff00000==0xd5300000
    target=word&31;u.reg_write(UC_ARM64_REG_X0+target,v[index]);seen.append(name);u.reg_write(UC_ARM64_REG_PC,pc+4)
  u.hook_add(UC_HOOK_CODE,hook);u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x70000);u.emu_start(base+start,base+0x70000,count=1000);assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000
  active=el in (4,8) and sre&1;expected=(daif&0x3c0)|((el&15)<<12)|(((sre if el in (4,8) else 0)&1)<<16)|(((pmr if active else 0)&255)<<24)|(((pending if active else 1023)&1023)<<32)|(((enabled if active else 0)&1)<<48)
  assert u.reg_read(UC_ARM64_REG_X0)==expected
  assert seen==['daif','el']+(['sre1' if el==4 else 'sre2'] if el in (4,8) else [])+(['pmr','pending','enabled'] if active else [])
  cases.append({'base':hex(base),'EL':el,'SRE':hex(sre),'reads':seen,'packed':hex(expected)})
print(json.dumps({'status':'PASS','scope':__doc__,'cases':cases},indent=2))

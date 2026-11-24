#!/usr/bin/env python3
"""Actual selected PMIC write shim vs original; SPMI protocol method modeled."""
from pathlib import Path
import argparse,hashlib,struct,json
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('directory',type=Path);a=p.parse_args();results=[]
for name,digest in [('PmicDxeLa.efi','238e16de6b8e2df0e91a95a0f9f69512324de09e66a7aa8908de823ea1b0f45f'),('PmicDxeLa.patched.efi','15e5ce5943bf55b6780b992687fd94d3677b62ba724ce5c9347b0f65082b498f')]:
 b=(a.directory/name).read_bytes();assert hashlib.sha256(b).hexdigest()==digest
 for base in [0x40000000,0x80000000]:
  for status in [0,7]:
   u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x80000);u.mem_write(base,b)
   def q(o,v):u.mem_write(base+o,struct.pack('<Q',v))
   q(0x3ea30,base+0x50000);q(0x50010,base+0x60000);calls=[]
   args=[0,2,1,0x1234,base+0x51000,1]
   def hook(uc,pc,size,data):
    if pc==base+0x70000:u.emu_stop()
    if pc==base+0x60000:
     actual=[u.reg_read(r) for r in [UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4,UC_ARM64_REG_X5,UC_ARM64_REG_X6]]
     assert actual==[base+0x50000]+args;calls.append(actual)
     u.reg_write(UC_ARM64_REG_X0,status);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
   u.hook_add(UC_HOOK_CODE,hook)
   for r,v in zip([UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4,UC_ARM64_REG_X5],args):u.reg_write(r,v)
   u.reg_write(UC_ARM64_REG_SP,base+0x7f000);u.reg_write(UC_ARM64_REG_LR,base+0x70000)
   u.emu_start(base+0x22d84,base+0x70004,count=10000);assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000
   patched='patched' in name;assert len(calls)==(0 if patched else 1);assert u.reg_read(UC_ARM64_REG_X0)==(0 if patched else status)
   results.append({'image':name,'base':hex(base),'modeledTransportStatus':status,'transportCalls':len(calls),'returned':u.reg_read(UC_ARM64_REG_X0)})
print(json.dumps({'status':'PASS','scope':__doc__,'cases':results},indent=2))

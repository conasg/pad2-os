#!/usr/bin/env python3
"""Selected SPMI public read/write ARM wrappers, modeled bus and TPL services."""
import argparse,hashlib,json,struct
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('image',type=Path);a=p.parse_args();b=a.image.read_bytes()
assert hashlib.sha256(b).hexdigest()=='6190e6a453d74fd4eb2bdc36aa1bfd78aa0f33d87c099deb494ed453f9b4ce70'
results=[]
for base in [0x40000000,0x80000000]:
 for read in [False,True]:
  for status in [0,7,8,28]:
   u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x80000);u.mem_write(base,b)
   def q(o,v):u.mem_write(base+o,struct.pack('<Q',v))
   q(0x7280,base+0x50000);q(0x50018,base+0x60000);q(0x50020,base+0x60004)
   events=[]
   def ret(v):u.reg_write(UC_ARM64_REG_X0,v);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
   def regs(n):return [u.reg_read(r) for r in [UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4,UC_ARM64_REG_X5,UC_ARM64_REG_X6,UC_ARM64_REG_X7][:n]]
   def hook(uc,pc,size,data):
    if pc==base+0x70000:u.emu_stop();return
    if pc==base+0x60000:assert regs(1)==[8];events.append('raise');ret(4)
    elif pc==base+0x60004:assert regs(1)==[4];events.append('restore');ret(0)
    elif pc==base+(0x274c if read else 0x2b54):
     assert regs(6)==[0,2,1,0x8f5e,base+0x51000,1];events.append('read' if read else 'write')
     if read:u.mem_write(regs(7)[6],struct.pack('<I',1 if status==0 else 0))
     else:assert bytes(u.mem_read(base+0x51000,1))==b'\0'
     ret(status)
   u.hook_add(UC_HOOK_CODE,hook)
   args=[base+0x7098,0,2,1,0x8f5e,base+0x51000,1,base+0x52000]
   for r,v in zip([UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4,UC_ARM64_REG_X5,UC_ARM64_REG_X6,UC_ARM64_REG_X7],args):u.reg_write(r,v)
   u.reg_write(UC_ARM64_REG_SP,base+0x7f000);u.reg_write(UC_ARM64_REG_LR,base+0x70000)
   u.emu_start(base+(0x13ec if read else 0x14ac),base+0x70004,count=10000)
   assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000 and u.reg_read(UC_ARM64_REG_X0)==status
   assert events==['raise','read' if read else 'write','restore']
   if read:assert struct.unpack('<I',u.mem_read(base+0x52000,4))[0]==(1 if status==0 else 0)
   results.append({'base':hex(base),'read':read,'status':status,'events':events})
print(json.dumps({'status':'PASS','scope':__doc__,'cases':results},indent=2))

#!/usr/bin/env python3
"""Original SCM protocol PAS shutdown ABI/results, with SMC modeled, at two bases.
No secure call is executed. Stock interrupted-call continuation remains native.
"""
import argparse,struct,hashlib,json
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('image',type=Path);a=p.parse_args();b=a.image.read_bytes();assert hashlib.sha256(b).hexdigest()=='17080673bd72743fb1fb5b31531ba907ab1d6a7aa6ce0689e04f2c26a44459e0';rows=[]
for base in (0x40000000,0x140000000):
 for mode in ('success','service-fails','unsupported','interrupted-once'):
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,b)
  pe=struct.unpack_from('<I',b,60)[0];rva,n=struct.unpack_from('<II',b,pe+24+112+5*8);off=rva
  while off<rva+n:
   page,size=struct.unpack_from('<II',b,off)
   for at in range(off+8,off+size,2):
    ent=struct.unpack_from('<H',b,at)[0]
    if ent>>12:
     assert ent>>12==10;pos=page+(ent&4095);u.mem_write(base+pos,struct.pack('<Q',struct.unpack_from('<Q',b,pos)[0]+base))
   off+=size
  def q(o,v):u.mem_write(base+o,struct.pack('<Q',v))
  def ret(value=0):u.reg_write(UC_ARM64_REG_X0,value);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
  q(0xb5a0,base+0x52000);q(0x52018,base+0x60000);q(0x52020,base+0x60004);q(0x50000,1);smcs=0;tpl=[]
  def hook(uc,pc,size,data):
   global smcs
   if pc==base+0x60000:tpl.append(u.reg_read(UC_ARM64_REG_X0));ret(8)
   elif pc==base+0x60004:assert u.reg_read(UC_ARM64_REG_X0)==8;ret()
   elif pc in (base+0x5808,base+0x5adc,base+0x1674):ret()
   elif pc==base+0x6fcc:
    if not smcs:
     assert [u.reg_read(r) for r in (UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4,UC_ARM64_REG_X5)]==[0x42000206,1,1,0,0,0]
    smcs+=1
    if mode=='interrupted-once' and smcs==1:u.reg_write(UC_ARM64_REG_X0,1)
    else:
     u.reg_write(UC_ARM64_REG_X0,(1<<64)-1 if mode=='unsupported' else 0)
     u.reg_write(UC_ARM64_REG_X1,5 if mode=='service-fails' else 0);u.reg_write(UC_ARM64_REG_X2,0);u.reg_write(UC_ARM64_REG_X3,0);u.reg_write(UC_ARM64_REG_X6,0)
    u.reg_write(UC_ARM64_REG_PC,pc+4)
  u.hook_add(UC_HOOK_CODE,hook)
  for r,v in zip((UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4),(base+0xb100,0x02000206,1,base+0x50000,base+0x51000)):u.reg_write(r,v)
  u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x70000);u.emu_start(base+0x2410,base+0x70000,count=20000)
  assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000
  status=u.reg_read(UC_ARM64_REG_X0);results=list(struct.unpack('<4Q',u.mem_read(base+0x51000,32)));assert bool(status)==(mode=='unsupported')
  if not status:assert results==[1,5 if mode=='service-fails' else 0,0,0]
  assert smcs==(2 if mode=='interrupted-once' else 1) and tpl==[8]
  rows.append({'base':hex(base),'case':mode,'status':hex(status),'results':results,'smcCalls':smcs})
print(json.dumps({'status':'PASS','scope':__doc__,'finding':'EFI_SUCCESS alone is insufficient: PAS service status is results[1], with results[0]=1 as the SCM return marker. Checked cleanup requires both.','cases':rows},indent=2))

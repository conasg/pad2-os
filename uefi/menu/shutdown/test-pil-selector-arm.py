#!/usr/bin/env python3
"""Actual native PIL partition selector, modeled protocol/handle enumeration.
Proves the private type GUID filters ordinary disk handles out; no device access.
"""
import argparse,hashlib,json,struct,uuid
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('image',type=Path);a=p.parse_args();b=a.image.read_bytes()
assert hashlib.sha256(b).hexdigest()=='83ad0edd3ee21ee20be2f275d6e32d7fd52b1080cee0b1dd1795a3cd604eb7b3'
private=uuid.UUID('243b3077-39a6-4f5c-9a73-12599e783621').bytes_le
basic=uuid.UUID('ebd0a0a2-b9e5-4433-87c0-68b6b72699c7').bytes_le
results=[]
for base in (0x40000000,0x80000000):
 for scenario,expected in [('unique',[3]),('absent',[]),('duplicate',[2,3]),('removable',[]),('bad-path',[])]:
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,b)
  def put(o,v):u.mem_write(base+o,struct.pack('<Q',v))
  def ret(v=0):u.reg_write(UC_ARM64_REG_X0,v);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
  put(0x1d288,base+0x60000);put(0x60000+39*8,base+0x70000);put(0x60000+19*8,base+0x70004)
  for h in (1,2,3):
   put(0x71000+(h-1)*8,h);put(0x80000+h*0x100+8,base+0x81000+h*0x100)
   u.mem_write(base+0x81000+h*0x100+4,bytes([int(h==3 and scenario=='removable'),1,1,1]))
   # Vendor20 + HD42 + End4, matching the production source descriptor.
   path=bytes([1,4,20,0])+private+bytes([4,1,42,0])+struct.pack('<IQQ',1,1,84665)+private+bytes([2,2])+bytes([127,255,4,0])
   if h==3 and scenario=='bad-path':path=path[:20]+bytes([3,1])+path[22:]
   u.mem_write(base+0x90000+h*0x100,path)
   guid=private if (h==3 and scenario!='absent') or (h==2 and scenario=='duplicate') else basic
   u.mem_write(base+0x92000+h*0x100,guid)
  u.mem_write(base+0xa0000,private);put(0xa0100,0);put(0xa0108,base+0xa0000)
  u.mem_write(base+0xa0300,struct.pack('<I',2));calls=[]
  def hook(uc,pc,size,data):
   if pc==base+0x70008:u.emu_stop();return
   if pc==base+0x91a4:ret();return
   if pc==base+0x70000:
    assert u.reg_read(UC_ARM64_REG_X0)==2
    assert bytes(u.mem_read(u.reg_read(UC_ARM64_REG_X1),16))==b[0x18158:0x18168]
    u.mem_write(u.reg_read(UC_ARM64_REG_X3),struct.pack('<Q',3));u.mem_write(u.reg_read(UC_ARM64_REG_X4),struct.pack('<Q',base+0x71000));ret()
   elif pc==base+0x70004:
    h=u.reg_read(UC_ARM64_REG_X0);g=bytes(u.mem_read(u.reg_read(UC_ARM64_REG_X1),16));out=u.reg_read(UC_ARM64_REG_X2)
    assert h in (1,2,3);calls.append(h)
    if g==b[0x18158:0x18168]:v=base+0x80000+h*0x100
    elif g==b[0x18108:0x18118]:v=base+0x90000+h*0x100
    elif g==b[0x18068:0x18078]:v=base+0x92000+h*0x100
    else:assert g==private;ret((1<<63)|3);return
    u.mem_write(out,struct.pack('<Q',v));ret()
   elif pc in (base+0x9210,base+0x9310):raise AssertionError('native assertion path')
  u.hook_add(UC_HOOK_CODE,hook)
  for r,v in zip((UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3),(0x16,base+0xa0100,base+0xa0200,base+0xa0300)):u.reg_write(r,v)
  u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x70008)
  u.emu_start(base+0x7654,base+0x7000c,count=10000)
  assert u.reg_read(UC_ARM64_REG_PC)==base+0x70008 and u.reg_read(UC_ARM64_REG_X0)==0
  n=struct.unpack('<I',u.mem_read(base+0xa0300,4))[0]
  handles=[struct.unpack('<Q',u.mem_read(base+0xa0200+i*24,8))[0] for i in range(n)]
  assert handles==expected,(scenario,handles,expected)
  results.append({'base':hex(base),'scenario':scenario,'matches':handles})
print(json.dumps({'status':'PASS','scope':'Original selector with modeled EFI boundaries; not a native firmware load test.','cases':results},indent=2))

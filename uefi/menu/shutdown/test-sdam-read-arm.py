#!/usr/bin/env python3
"""Execute retained public SDAM read path with modeled PMIC bus and context."""
import argparse,hashlib,json,struct
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('image',type=Path);a=p.parse_args()
b=a.image.read_bytes();results=[]
for base in (0x40000000,0x80000000):
 for value in (0,1,2,14,15,255,None):
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x80000);u.mem_write(base,b)
  def q(o,v):u.mem_write(base+o,struct.pack('<Q',v))
  def w(o,v):u.mem_write(base+o,struct.pack('<I',v))
  def ret(v=0):u.reg_write(UC_ARM64_REG_X0,v);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
  q(0x50000,base+0x51000);w(0x51000,7)
  q(0x50008,base+0x52000);u.mem_write(base+0x52000,struct.pack('<HH',0x100,0x40))
  u.mem_write(base+0x50010,b'\x10');q(0x50018,base+0x53000);w(0x53000+15*4,64)
  u.mem_write(base+0x50020,struct.pack('<H',0x7000));q(0x50028,base+0x54000)
  u.mem_write(base+0x55000,b'\xaa');reads=[]
  def hook(uc,pc,size,data):
   if pc==base+0x70000:u.emu_stop();return
   assert pc!=base+0xf934,'PMIC write path reached'
   if pc in (base+0x176b4,base+0xee24,base+0xee34):ret()
   elif pc==base+0x17920:
    assert u.reg_read(UC_ARM64_REG_X0)==0;ret(base+0x50000)
   elif pc==base+0xf9b8:
    args=[u.reg_read(r) for r in (UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3)]
    assert args==[7,0x7f5e,1,base+0x55000],args
    reads.append(args)
    if value is not None:u.mem_write(args[3],bytes([value]))
    ret(1 if value is None else 0)
  u.hook_add(UC_HOOK_CODE,hook)
  for r,v in zip((UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4),(0,15,30,1,base+0x55000)):u.reg_write(r,v)
  u.reg_write(UC_ARM64_REG_SP,base+0x7f000);u.reg_write(UC_ARM64_REG_LR,base+0x70000)
  u.emu_start(base+0x3610,base+0x70004,count=10000)
  assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000 and len(reads)==1
  assert u.reg_read(UC_ARM64_REG_X0)==((1<<63)|7 if value is None else 0)
  assert bytes(u.mem_read(base+0x55000,1))==bytes([0xaa if value is None else value])
  results.append({'base':hex(base),'value':value,'reads':1,'writes':0})
print(json.dumps({'status':'PASS','imageSHA256':hashlib.sha256(b).hexdigest(),'scope':'Original read wrapper/driver; modeled initialization, PMIC context and bus. Not live hardware validation.','cases':results},indent=2))

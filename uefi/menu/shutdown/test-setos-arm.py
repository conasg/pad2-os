#!/usr/bin/env python3
"""Execute original SetOS instructions against a modeled SDAM read/write boundary.
No physical PMIC or device access. Includes mismatched readback regression.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('image',type=Path);a=p.parse_args()
b=a.image.read_bytes();assert hashlib.sha256(b).hexdigest()=='238e16de6b8e2df0e91a95a0f9f69512324de09e66a7aa8908de823ea1b0f45f'
cases=[]
for base in (0x40000000,0x80000000):
 for old,mode,fault in [(v,m,None) for v in range(256) for m in (0,1)]+[(1,0,f) for f in ('read','write','readback','mismatch')]+[(1,2,None)]:
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x80000);u.mem_write(base,b)
  reads=[];writes=[];state=[old]
  def ret(v=0):u.reg_write(UC_ARM64_REG_X0,v);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
  def hook(uc,pc,size,data):
   if pc==base+0x70000:u.emu_stop();return
   if pc in (base+0x3658,base+0x3664):ret()
   elif pc in (base+0x172b4,base+0x171a8):
    args=[u.reg_read(r) for r in (UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4)]
    assert args[:4]==[0,15,30,1]
    if pc==base+0x172b4:
     reads.append(args)
     if (fault=='read' and len(reads)==1) or (fault=='readback' and len(reads)==2):ret(1)
     else:u.mem_write(args[4],bytes([old if fault=='mismatch' else state[0]]));ret()
    else:
     value=u.mem_read(args[4],1)[0];writes.append(value)
     if fault=='write':ret(1)
     else:state[0]=value;ret()
  u.hook_add(UC_HOOK_CODE,hook)
  u.reg_write(UC_ARM64_REG_X0,mode);u.reg_write(UC_ARM64_REG_SP,base+0x7f000);u.reg_write(UC_ARM64_REG_LR,base+0x70000)
  u.emu_start(base+0x28228,base+0x70004,count=10000)
  assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000
  expected=(1<<63)|2 if mode>1 else (1<<63)|7 if fault in ('read','write','readback') else 0
  assert u.reg_read(UC_ARM64_REG_X0)==expected
  assert writes==([] if mode>1 or fault=='read' else [(old&14)|mode])
  cases.append({'base':hex(base),'old':old,'mode':mode,'fault':fault,'writes':writes,'status':hex(expected)})
print(json.dumps({'status':'PASS','count':len(cases),'scope':'Original setter instructions; modeled SDAM operations only. No hardware access.','readbackMismatchReturnsSuccess':True,'cases':cases},indent=2))

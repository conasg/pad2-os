#!/usr/bin/env python3
"""Replay original HAL detach mask ABI and destroy ownership checks.
Client-query/allocation/MMIO boundaries modeled; original HAL detach, actual
software list removal/string/copy helpers, and destroy instructions run.
The full ARID 0x03000000 comes from original UsbConfig init43BC.
Wrong-id reproduces detach0 then destroy1 without clearing the stream.
"""
import argparse,struct,json,hashlib
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('image',type=Path);a=p.parse_args();blob=a.image.read_bytes();assert hashlib.sha256(blob).hexdigest()=='6b7cf24417a08ea86f23ec0574e421758fe234e1c3ab82737227c6e2d2420d44';rows=[]
for base in [0x40000000,0x140000000]:
 for mode in ['zero-mask','wrong-id','wrong-mask','still-attached','busy-node']:
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,blob)
  def q(off,v):u.mem_write(base+off,struct.pack('<Q',v))
  def w(off,v):u.mem_write(base+off,struct.pack('<I',v))
  def get(off):return struct.unpack('<I',u.mem_read(base+off,4))[0]
  def arg(i):return u.reg_read(UC_ARM64_REG_X0+i)
  def ret(v=0):u.reg_write(UC_ARM64_REG_X0,v);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
  q(0x51030,base+0x53000);w(0x51038,0 if mode=='busy-node' else 1);q(0x53000,0x15000000);w(0x5300c,2);q(0x53010,base+0x55000);q(0x53018,0);u.mem_write(base+0x50000,b'USB0\0');u.mem_write(base+0x55000,b'USB0\0'+bytes(27)+struct.pack('<16I',0x03000000,*([0xffffffff]*15))+bytes(8));writes=[];frees=[]
  def hook(uc,pc,size,data):
   if pc==base+0x4ac0:assert arg(0)==base+0x50000;u.mem_write(arg(1),struct.pack('<4I',1,0,0,0));ret()
   elif pc==base+0x2f0c:assert arg(0)==32;ret(base+0x56000)
   elif pc==base+0x4c48:
    assert [arg(i) for i in range(4)]==[base+0x50000,0,1,base+0x56000];u.mem_write(base+0x56000,struct.pack('<4I2Q',0,0,0x43,0,0x15000000,0));ret()
   elif pc==base+0x1bb0:assert [arg(i) for i in range(3)]==[base+0x53000,base+0x50000,0 if mode=='wrong-id' else 0x03000000]
   elif pc==base+0x2374:assert arg(0)==0x15000000;u.mem_write(arg(1),bytes([2])+bytes(7));ret()
   elif pc==base+0x235c:assert [arg(i) for i in range(2)]==[0x15000000,0];u.mem_write(arg(2),struct.pack('<I',0xffff0043));ret()
   elif pc in [base+0x2348,base+0x2334]:assert [arg(i) for i in range(3)]==[0x15000000,0,0];writes.append(hex(pc-base));ret()
   elif pc==base+0x22ec:assert [arg(i) for i in range(3)]==[0x15000000,2,65791];writes.append('clear-domain-context');ret()
   elif pc==base+0x2f4c:ptr=arg(0);assert ptr in [base+0x55000,base+0x56000,base+0x53000,base+0x51000] and ptr not in frees;frees.append(ptr);ret()
  u.hook_add(UC_HOOK_CODE,hook)
  def run(pc,args):
   for i,v in enumerate(args):u.reg_write(UC_ARM64_REG_X0+i,v)
   u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x90000);u.emu_start(base+pc,base+0x90000,count=100000);assert u.reg_read(UC_ARM64_REG_PC)==base+0x90000;return arg(0)
  if mode in ['zero-mask','wrong-id','wrong-mask']:
   status=run(0x1cdc,[base+0x51000,base+0x50000,0 if mode=='wrong-id' else 0x03000000,int(mode=='wrong-mask')]);assert status==(0 if mode!='wrong-mask' else 23)
   assert get(0x51038)==int(mode=='wrong-mask');assert len(writes)==(2 if mode=='zero-mask' else 0)
   if mode=='wrong-id':
    assert run(0x1644,[base+0x51000])==1 and get(0x55020)==0x03000000
   elif not status:
    ds=run(0x1644,[base+0x51000]);assert ds==0 and frees==[base+0x55000,base+0x56000,base+0x53000,base+0x51000]
  else:
   status=run(0x1644,[base+0x51000]);assert status==(22 if mode=='still-attached' else 1) and not writes and not frees
  rows.append({'base':hex(base),'mode':mode,'status':status,'remainingDomainRefs':get(0x51038),'modeledHardwareWrites':writes,'frees':len(frees),'deviceListPresent':bool(struct.unpack('<Q',u.mem_read(base+0x53010,8))[0]),'destroyStatus':(1 if mode=='wrong-id' else 0 if mode=='zero-mask' else None)})
print(json.dumps({'status':'PASS','scope':__doc__,'cases':rows},indent=2))

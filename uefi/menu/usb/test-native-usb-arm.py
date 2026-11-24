#!/usr/bin/env python3
"""Execute pinned native xHCI binding and original USB exit cleanup; MMIO mocked."""
from pathlib import Path
import struct,json,hashlib,argparse
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('directory',type=Path);a=p.parse_args();rows=[]
regs=[UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4,UC_ARM64_REG_X5,UC_ARM64_REG_X6,UC_ARM64_REG_X7]
def fixture(blob,base):
 u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x80000);u.mem_write(base,blob)
 def q(o,v):u.mem_write(base+o,struct.pack('<Q',v))
 def values(n):return [u.reg_read(r) for r in regs[:n]]
 def ret(v=0):u.reg_write(UC_ARM64_REG_X0,v);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
 def run(pc,args):
  for r,v in zip(regs,args):u.reg_write(r,v)
  u.reg_write(UC_ARM64_REG_SP,base+0x7f000);u.reg_write(UC_ARM64_REG_LR,base+0x70000)
  u.emu_start(base+pc,base+0x70000,count=30000);assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000
 return u,q,values,ret,run
pci=(a.directory/'XhciPciEmulationDxe/XhciPciEmulationDxe.efi').read_bytes();assert hashlib.sha256(pci).hexdigest()=='93ab53024f26a49ee73e4541a687986e1117a257bab30f62791404e41753af89'
for base in [0x40000000,0x140000000]:
 for core,mode,status in [(0,1,0),(5,1,0),(6,1,(1<<63)|3),(0,4,(1<<63)|3)]:
  u,q,v,ret,run=fixture(pci,base);q(0x8288,base+0x50000);q(0x50118,base+0x60000);q(0x50120,base+0x60004);q(0x51028,base+0x51000)
  u.mem_write(base+0x52088,struct.pack('<II',core,mode));events=[]
  def hook(uc,pc,size,data):
   if pc==base+0x60000:
    args=v(6);assert args[0]==base+0x53000 and args[3:]==[base+0x51000,base+0x53000,16];u.mem_write(args[2],struct.pack('<Q',base+0x52000));events.append('open');ret()
   elif pc==base+0x60004:events.append('close');ret()
  u.hook_add(UC_HOOK_CODE,hook);run(0x14a0,[base+0x51000,base+0x53000]);assert u.reg_read(UC_ARM64_REG_X0)==status and events==['open','close'];rows.append({'test':'supported','base':hex(base),'core':core,'role':mode,'status':status})
 for attach in [0,1]:
  blob=(a.directory/'UsbConfigDxe/UsbConfigDxe.efi').read_bytes();assert hashlib.sha256(blob).hexdigest()=='1a2cad0c3860e983b855de5c5ded8e77a32cea525f0a4715c18579692bd4963a'
  u,q,v,ret,run=fixture(blob,base);q(0x14820,base+0x50000);q(0x50070,base+0x60000);q(0x14410,base+0x51000);q(0x51060,base+0x60004)
  q(0x14418,base+0x52000);q(0x148a8,base+0x53000);q(0x53018,base+0x60008);q(0x53008,base+0x6000c);q(0x148b0,0x1234)
  q(0x148e8,0x111);q(0x148c0,0x222);q(0x147c0,0x333);q(0x147c8,0x444);u.mem_write(base+0x148b8,bytes([1,attach]));events=[]
  def hook(uc,pc,size,data):
   if pc==base+0x60000:events.append('close-'+hex(v(1)[0]));ret()
   elif pc==base+0x60004:assert v(2)==[base+0x51000,1];events.append('core-stop');ret()
   elif pc==base+0xa7f0:events.append('core-release');ret()
   elif pc==base+0xae30:events.append('port-release');ret()
   elif pc==base+0x60008:assert v(3)==[0x1234,base+0x10d53,0];events.append('detach');ret()
   elif pc==base+0x6000c:assert v(1)==[0x1234];events.append('destroy');ret()
  u.hook_add(UC_HOOK_CODE,hook);run(0x17b8,[])
  expected=['close-0x111','close-0x222','core-stop','core-release','port-release']+(['detach'] if attach else [])+['destroy','close-0x333','close-0x444'];assert events==expected,events
  for o in [0x148e8,0x148c0,0x148b0,0x147c0,0x147c8]:assert struct.unpack('<Q',u.mem_read(base+o,8))[0]==0
  rows.append({'test':'original-exit-cleanup','base':hex(base),'attached':attach,'events':events})
for base in [0x40000000,0x140000000]:
 for failure in [False,True]:
  blob=(a.directory/'UsbConfigDxe/UsbConfigDxe.efi').read_bytes();u,q,v,ret,run=fixture(blob,base)
  q(0x14820,base+0x50000);q(0x50048,base+0x60000);q(0x50110,base+0x60004)
  q(0x14410,base+0x51000);q(0x51060,base+0x60008);q(0x14418,base+0x52000)
  q(0x148a8,base+0x53000);q(0x53018,base+0x6000c);q(0x53008,base+0x60010)
  q(0x148b0,0x1234);u.mem_write(base+0x148b8,bytes([1,1]));q(0x14400,0x4321);u.mem_write(base+0x144ac,struct.pack('<I',1))
  events=[];freed=set()
  def hook(uc,pc,size,data):
   if pc==base+0x60004:assert v(3)==[0x4321,0,0];events.append('disconnect');ret((1<<63)|7 if failure else 0)
   elif pc==base+0x60000:
    ptr=v(1)[0];assert ptr in (base+0x51000,base+0x52000) and ptr not in freed;freed.add(ptr);events.append('core-free' if ptr==base+0x51000 else 'port-free');ret()
   elif pc==base+0x60008:assert v(2)==[base+0x51000,1];events.append('core-stop');ret()
   elif pc==base+0x6000c:assert v(3)==[0x1234,base+0x10d53,0];events.append('detach');ret()
   elif pc==base+0x60010:assert v(1)==[0x1234];events.append('destroy');ret()
   elif pc==base+0x1bc0:ret()
   elif pc==base+0x1cc0:raise AssertionError('native assert')
  u.hook_add(UC_HOOK_CODE,hook);run(0x15f0,[base+0x14550,0,1]);status=u.reg_read(UC_ARM64_REG_X0)
  assert bool(status)==failure
  if failure:assert events==['disconnect'] and struct.unpack('<Q',u.mem_read(base+0x14400,8))[0]==0x4321
  else:
   assert struct.unpack('<Q',u.mem_read(base+0x14400,8))[0]==0 and struct.unpack('<I',u.mem_read(base+0x144ac,4))[0]==0x10000
   # Owning C adapter closed/unpublished all event/config interfaces first.
   for off in (0x148e8,0x148c0,0x147c0,0x147c8):q(off,0)
   run(0x17b8,[]);assert events==['disconnect','core-stop','core-free','port-free','detach','destroy']
   assert struct.unpack('<Q',u.mem_read(base+0x148b0,8))[0]==0
   # Original exit release leaves dangling pointers and initialized flag!
   assert struct.unpack('<Q',u.mem_read(base+0x14410,8))[0]==base+0x51000 and u.mem_read(base+0x148b8,1)==b'\1'
  rows.append({'test':'controlled-stop-and-original-release','base':hex(base),'disconnectFails':failure,'events':events,'nativeReleaseNotIdempotent':not failure})
print(json.dumps({'status':'PASS' ,'scope':__doc__,'cases':rows},indent=2))

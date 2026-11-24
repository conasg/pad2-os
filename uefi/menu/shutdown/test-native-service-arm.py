#!/usr/bin/env python3
"""Actual native service constructors/HOB lookup; UEFI locate and HOB-list root modeled."""
import argparse,struct,json,hashlib,uuid
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('image',type=Path);a=p.parse_args();b=a.image.read_bytes()
assert hashlib.sha256(b).hexdigest()=='4caf403f422460b4857265d016e6aa44dbbf0c1d491b92be834380f77866464e'
results=[]
for base in [0x40000000,0x80000000]:
 for scenario in ['protocol','fallback','fallback-after-other','absent']:
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,b)
  def q(o,v):u.mem_write(base+o,struct.pack('<Q',v))
  def ret(v=0):u.reg_write(UC_ARM64_REG_X0,v);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
  pe=struct.unpack_from('<I',b,60)[0];pos,size=struct.unpack_from('<II',b,pe+24+112+40);end=pos+size
  while pos<end:
   page,n=struct.unpack_from('<II',b,pos)
   for at in range(pos+8,pos+n,2):
    e=struct.unpack_from('<H',b,at)[0]
    if e>>12==10:
     o=page+(e&4095);q(o,struct.unpack_from('<Q',b,o)[0]+base)
   pos+=n
  q(0xb3f0,base+0x40000);q(0x40000+40*8,base+0x60000)
  q(0x51000+72,base+0x52000);q(0x52000+32,base+0x60004)
  guid=uuid.UUID('8ec2bd8d-56d7-49ef-8796-631778f8ebf8').bytes_le
  hob=struct.pack('<HHI',4,32,0)+guid+struct.pack('<Q',base+0x51000)
  if scenario=='absent':hob=bytes()
  if scenario=='fallback-after-other':hob=struct.pack('<HHI',4,24,0)+bytes(16)+hob
  hob+=struct.pack('<HHI',0xffff,8,0);u.mem_write(base+0x50000,hob)
  def hook(uc,pc,size,unused):
   at=pc-base
   if at==0x70000:u.emu_stop()
   elif at==0x60000:
    u.mem_write(u.reg_read(UC_ARM64_REG_X2),struct.pack('<Q',base+0x51000 if scenario=='protocol' else 0));ret(0 if scenario=='protocol' else (1<<63)|14)
   elif at==0x3ae8:ret(base+0x50000)
   elif at==0x60004:ret(0x1234)
  u.hook_add(UC_HOOK_CODE,hook)
  def call(at):
   u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x70000);u.emu_start(base+at,base+0x70004,count=100000)
   assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000
   return u.reg_read(UC_ARM64_REG_X0)
  assert call(0x35a0)==0
  status=call(0x36d4);assert (status==0)==(scenario!='absent')
  if not status:assert call(0x36bc)==0x1234
  results.append({'base':hex(base),'scenario':scenario,'status':hex(status)})
print(json.dumps({'status':'PASS','scope':__doc__,'cases':results},indent=2))

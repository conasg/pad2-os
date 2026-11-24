#!/usr/bin/env python3
"""Original PIL config copying/registration/context ownership at two bases.
Metadata/authentication handlers and allocation/time/log boundaries are modeled;
this is a pointer-contract replay, never a firmware load or auth bypass.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('image',type=Path);a=p.parse_args();b=a.image.read_bytes();assert hashlib.sha256(b).hexdigest()=='83ad0edd3ee21ee20be2f275d6e32d7fd52b1080cee0b1dd1795a3cd604eb7b3';rows=[]
for base in (0x40000000,0x140000000):
 for mode in ('existing-copy','new-register','retail-rejected','already-running'):
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,b)
  pe=struct.unpack_from('<I',b,60)[0];off,n=struct.unpack_from('<II',b,pe+24+112+5*8);end=off+n
  while off<end:
   page,sz=struct.unpack_from('<II',b,off)
   for at in range(off+8,off+sz,2):
    ent=struct.unpack_from('<H',b,at)[0]
    if ent>>12:
     assert ent>>12==10;pos=page+(ent&4095);u.mem_write(base+pos,struct.pack('<Q',struct.unpack_from('<Q',b,pos)[0]+base))
   off+=sz
  def q(o,v):u.mem_write(base+o,struct.pack('<Q',v))
  def w(o,v):u.mem_write(base+o,struct.pack('<I',v))
  def ret(value=0):u.reg_write(UC_ARM64_REG_X0,value);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
  incoming=bytearray(568);struct.pack_into('<Q',incoming,0,1);struct.pack_into('<I',incoming,8,2);incoming[12:32]='FULL_ADSP\0'.encode('utf-16le');struct.pack_into('<I',incoming,236,1)
  u.mem_write(base+0x50000,bytes(incoming));u.mem_write(base+0x188b8,bytes(incoming));w(0x1cfb8,0 if mode=='new-register' else 1)
  w(0x186a4,0 if mode=='retail-rejected' else 1);q(0x186a8,base+0x188b8)
  w(0x18494,0);u.mem_write(base+0x18498,bytes(32*16));ops=[]
  if mode=='already-running':w(0x18494,1);q(0x18498,base+0x188b8);q(0x184a0,base+0x51000);w(0x5102c,1)
  for i in range(1,8):q(0x130c0+i*8,base+0x60000+i*4)
  def hook(uc,pc,size,data):
   if pc in (base+0xc358,base+0x9210,base+0x4fe0,base+0x3e58):ret()
   elif pc==base+0x907c:assert u.reg_read(UC_ARM64_REG_X0)==192;ret(base+0x51000)
   elif base+0x60004<=pc<=base+0x6001c:
    assert u.reg_read(UC_ARM64_REG_X0)==base+0x18498;ops.append((pc-base-0x60000)//4);ret()
   elif pc==base+0x9310:raise AssertionError('native ASSERT')
  u.hook_add(UC_HOOK_CODE,hook);u.reg_write(UC_ARM64_REG_X0,base+0x50000);u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x70000)
  u.emu_start(base+0x1880,base+0x70000,count=100000);assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000
  status=u.reg_read(UC_ARM64_REG_X0);assert status==(5 if mode=='retail-rejected' else 9 if mode=='already-running' else 0),(mode,status)
  assert bytes(u.mem_read(base+0x50000,568))==incoming and bytes(u.mem_read(base+0x188b8,568))==incoming
  if not status:
   assert struct.unpack('<2Q',u.mem_read(base+0x18498,16))==(base+0x188b8,base+0x51000)
   assert struct.unpack('<I',u.mem_read(base+0x5102c,4))[0]==1 and ops==list(range(1,8))
  else:assert not ops
  rows.append({'base':hex(base),'case':mode,'status':status,'handlerBoundaries':ops})
print(json.dumps({'status':'PASS','scope':__doc__,'finding':'PIL copies input into registered static slots at image+0x188b8 with568-byte stride/count1cfb8; contexts point to that static array. Input remains unchanged. Code-backed config validation must require exact image/table/stride/count identity before allowing Code memory.','cases':rows},indent=2))

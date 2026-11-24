#!/usr/bin/env python3
"""Execute original VCS instructions with relocated restricted table; model external services."""
import argparse, hashlib, json, struct
from pathlib import Path
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm64_const import *
p = argparse.ArgumentParser()
p.add_argument('--original', type=Path, required=True)
p.add_argument('--restricted', type=Path, required=True)
a = p.parse_args()
original = a.original.read_bytes(); restricted = a.restricted.read_bytes()
assert hashlib.sha256(original).hexdigest() == '4caf403f422460b4857265d016e6aa44dbbf0c1d491b92be834380f77866464e'
assert len(original) == len(restricted)
assert struct.unpack_from('<QI', restricted, 0x7be0) == (0x97a0, 2)
import importlib.util
spec=importlib.util.spec_from_file_location('vcs_builder',Path(__file__).with_name('prepare-vcs-lpi-driver.py'))
builder=importlib.util.module_from_spec(spec);spec.loader.exec_module(builder)
assert restricted==builder.restrict(original,True)
results=[]
for base in (0x40000000, 0x80000000):
 for fault in ['success','request-zero','missing-protocol','transport-error']:
  narrowed,image=True,restricted
  expected=[0x97a0,0x98b0] if narrowed else [0x9250+272*i for i in range(9)]
  for operation in ['init']:
   u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,image)
   def q(off,value):u.mem_write(base+off,struct.pack('<Q',value))
   def getq(ptr):return struct.unpack('<Q',u.mem_read(ptr,8))[0]
   def string(ptr):
    out=b''
    while True:
     c=bytes(u.mem_read(ptr,1));ptr+=1
     if c==b'\0':return out
     out+=c
   def ret(value=0):u.reg_write(UC_ARM64_REG_X0,value);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
   pe=struct.unpack_from('<I',image,60)[0];opt=pe+24
   pos,size=struct.unpack_from('<II',image,opt+112+5*8);end=pos+size;relocs=[]
   while pos<end:
    page,length=struct.unpack_from('<II',image,pos);assert length>=8
    for at in range(pos+8,pos+length,2):
     entry=struct.unpack_from('<H',image,at)[0]
     if entry>>12==10:
      rva=page+(entry&4095);q(rva,struct.unpack_from('<Q',image,rva)[0]+base);relocs.append(rva)
     else:assert entry>>12==0
    pos+=length
   assert 0x7be0 in relocs
   visited=[];rpmh=[];registers=[]
   q(0xb3f0,base+0x40000);q(0x40000+40*8,base+0x60000)
   q(0x41000+19*8,base+0x60004)
   def hook(uc,pc,size,unused):
    at=pc-base
    if at==0x70000:u.emu_stop();return
    if at==0x60000:
     if fault=='missing-protocol':ret((1<<63)|14)
     else:u.mem_write(u.reg_read(UC_ARM64_REG_X2),struct.pack('<Q',base+0x41000));ret()
    elif at==0x60004:
     rpmh.append(1)
     u.mem_write(u.reg_read(UC_ARM64_REG_X5),struct.pack('<I',0 if fault=='request-zero' else 123))
     ret((1<<63)|7 if fault=='transport-error' else 0)
    elif at==0x29c8:ret()
   u.hook_add(UC_HOOK_CODE,hook)
   entry=0x6978
   u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x70000)
   u.emu_start(base+entry,base+0x70004,count=100000)
   assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000
   status=u.reg_read(UC_ARM64_REG_X0)
   assert (status==0)==(fault in ['success','request-zero']),(fault,hex(status))
   assert len(rpmh)==(0 if fault=='missing-protocol' else 1)
   results.append({'base':hex(base),'restricted':narrowed,'operation':operation,'fault':fault,'visited':[hex(x) for x in visited],'rpmhCalls':len(rpmh),'status':hex(status)})
print(json.dumps({'status':'PASS','scope':'Actual patched native RPMh wrapper; mocked protocol lookup and controller call. Zero request id accepted, EFI errors rejected. No hardware qualification.','cases':results},indent=2))

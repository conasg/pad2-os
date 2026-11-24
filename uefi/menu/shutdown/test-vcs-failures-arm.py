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
 for fault in ['success','client-missing','address-missing','rpmh-error','config-error']:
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
   def hook(uc,pc,size,unused):
    at=pc-base
    if at==0x70000:u.emu_stop();return
    if at==0x1cec: # all original rail/config descriptors are supported in this model
     visited.append(u.reg_read(UC_ARM64_REG_X0)-base);ret(1)
    elif at==0x17ec and fault=='config-error':ret(7)
    elif at==0x6868:ret(0 if fault=='client-missing' else base+0x60000) # native RPMh create boundary
    elif at==0x6aa0:ret(0 if fault=='address-missing' else 0x1234) # command DB address boundary
    elif at==0x6978:
     rpmh.append([u.reg_read(r) for r in [UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4]]);ret((1<<63)|7 if fault=='rpmh-error' else 0)
    elif at==0x1e1c:
     registers.append(u.reg_read(UC_ARM64_REG_X1)-base);ret()
    elif at==0x43a8:ret(0 if string(u.reg_read(UC_ARM64_REG_X0))==string(u.reg_read(UC_ARM64_REG_X1)) else 1)
    elif at==0x4280:ret()
   u.hook_add(UC_HOOK_CODE,hook)
   if operation=='init':entry=0x18f0
   elif operation=='register':
    entry=0x2404;q(0x50000,base+0x7bd0);u.reg_write(UC_ARM64_REG_X0,base+0x50000)
   else:
    entry=0x16e0
    name={'lookup-mx':b'/vcs/vdd_lpi_mx','lookup-alias':b'/vcs/vdd_ssc_int','lookup-excluded':b'/vcs/vdd_gx'}[operation]
    u.mem_write(base+0x51000,name+b'\0');u.reg_write(UC_ARM64_REG_X0,base+0x51000);u.reg_write(UC_ARM64_REG_X1,base+0x52000)
   u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x70000)
   u.emu_start(base+entry,base+0x70004,count=100000)
   assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000
   status=u.reg_read(UC_ARM64_REG_X0)
   if operation=='init':
    assert (status==0)==(fault=='success'),(fault,hex(status))
    assert visited==(expected if fault=='success' else expected[:1])
    assert len(rpmh)==(2 if fault=='success' else 1 if fault=='rpmh-error' else 0)
    assert all(call[1:]==[1,0,0x1234,0] for call in rpmh)
   elif operation=='register':assert status==0 and visited==expected and registers==expected
   else:
    excluded=narrowed and operation=='lookup-excluded'
    assert (status==0)==(not excluded)
    assert getq(base+0x52000)==(0 if excluded else base+{'lookup-mx':0x97a0,'lookup-alias':0x98b0,'lookup-excluded':0x9690}[operation])
   results.append({'base':hex(base),'restricted':narrowed,'operation':operation,'fault':fault,'visited':[hex(x) for x in visited],'rpmhCalls':len(rpmh),'status':hex(status)})
print(json.dumps({'status':'PASS','scope':'Actual restricted initialization and fail-closed branches with PE relocations; injected client/address/config/controller failures. Native RPMh wrapper tested separately. No hardware qualification.','cases':results},indent=2))

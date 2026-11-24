"""Native SMEM wrapper error preservation with partition-only allocation.
Backend allocator/legacy fallback modeled; native wrappers/status translation run.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('image',type=Path);a=p.parse_args();b=a.image.read_bytes();assert hashlib.sha256(b).hexdigest()=='cc8d958a7fe5a01e31c0eddb52e2f11747adebf36273bf103c48ae531a1e5c79';rows=[]
for base in (0x40000000,0x140000000):
 for flags in (0,0x40000000):
  for native in (0,-1,-3,-5,-6):
   u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,b)
   pe=struct.unpack_from('<I',b,60)[0];off,n=struct.unpack_from('<II',b,pe+24+112+5*8);end=off+n
   while off<end:
    page,size=struct.unpack_from('<II',b,off)
    for at in range(off+8,off+size,2):
     x=struct.unpack_from('<H',b,at)[0]
     if x>>12:
      assert x>>12==10;pos=page+(x&4095);u.mem_write(base+pos,struct.pack('<Q',struct.unpack_from('<Q',b,pos)[0]+base))
    off+=size
   def q(at,v):u.mem_write(base+at,struct.pack('<Q',v))
   def w(at,v):u.mem_write(base+at,struct.pack('<I',v))
   w(0x8218,3);u.mem_write(base+0x8208,struct.pack('<H',1024));q(0x8210,base+0x50000);q(0x50010,base+0x60000)
   u.mem_write(base+0x51000,struct.pack('<4Q',2|(429<<32),340,0,flags));fallback=[]
   def ret(v=0):u.reg_write(UC_ARM64_REG_X0,v&((1<<64)-1));u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
   def hook(uc,pc,n,data):
    if pc==base+0x60000:
     assert u.reg_read(UC_ARM64_REG_X0)==base+0x51000
     if native==0:q(0x51010,base+0x52000)
     ret(native&0xffffffff)
    elif pc==base+0x1f08:fallback.append(True);ret(base+0x53000)
    elif pc==base+0x14f8:ret()
   u.hook_add(UC_HOOK_CODE,hook);u.reg_write(UC_ARM64_REG_X0,base+0x51000);u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0xf0000)
   u.emu_start(base+0x14ac,base+0xf0000,count=3000);assert u.reg_read(UC_ARM64_REG_PC)==base+0xf0000
   result=u.reg_read(UC_ARM64_REG_X0)
   expected={0:0,-1:(1<<63)|3,-3:(1<<63)|9,-5:(1<<63)|20,-6:(1<<63)|4}[native]
   if flags==0 and native not in (0,-6):expected=0;assert fallback
   else:assert not fallback
   assert result==expected,(flags,native,hex(result),hex(expected))
   rows.append({'base':hex(base),'flags':hex(flags),'backend':native,'status':hex(result),'legacyFallback':bool(fallback)})
print(json.dumps({'status':'PASS','scope':__doc__,'cases':rows},indent=2))

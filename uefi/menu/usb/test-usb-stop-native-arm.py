"""Original UsbConfig15F0->56A0 propagates modeled driver disconnect failures.
Executes native instructions at two relocations; no USB hardware/MMIO modeled.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('image',type=Path);a=p.parse_args();b=a.image.read_bytes();assert hashlib.sha256(b).hexdigest()=='1a2cad0c3860e983b855de5c5ded8e77a32cea525f0a4715c18579692bd4963a';rows=[]
for base in (0x40000000,0x140000000):
 for status in (0,0x8000000000000012,0x8000000000000007,0x800000000000000f,0x8000000000000006):
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,b)
  pe=struct.unpack_from('<I',b,60)[0];off,size=struct.unpack_from('<II',b,pe+24+112+5*8);end=off+size
  while off<end:
   page,size=struct.unpack_from('<II',b,off)
   for at in range(off+8,off+size,2):
    x=struct.unpack_from('<H',b,at)[0]
    if x>>12:
     assert x>>12==10;pos=page+(x&4095);u.mem_write(base+pos,struct.pack('<Q',struct.unpack_from('<Q',b,pos)[0]+base))
   off+=size
  def q(at,v):u.mem_write(at,struct.pack('<Q',v))
  bs=base+0x60000;stub=base+0x62000;handle=base+0x80000;stop=base+0xf0000
  q(base+0x14820,bs);q(bs+34*8,stub);q(base+0x14400,handle);u.mem_write(base+0x144ac,struct.pack('<I',1));u.mem_write(base+0x144b0,b'\0');calls=[]
  def hook(uc,pc,n,data):
   if pc==stub:
    assert uc.reg_read(UC_ARM64_REG_X0)==handle and uc.reg_read(UC_ARM64_REG_X1)==0
    calls.append('DisconnectController');uc.reg_write(UC_ARM64_REG_X0,status);uc.reg_write(UC_ARM64_REG_PC,uc.reg_read(UC_ARM64_REG_LR))
   elif pc==base+0x1bc0:
    uc.reg_write(UC_ARM64_REG_X0,0);uc.reg_write(UC_ARM64_REG_PC,uc.reg_read(UC_ARM64_REG_LR))
  u.hook_add(UC_HOOK_CODE,hook);u.reg_write(UC_ARM64_REG_X0,base+0x14420);u.reg_write(UC_ARM64_REG_X1,0);u.reg_write(UC_ARM64_REG_X2,1);u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,stop)
  u.emu_start(base+0x15f0,stop,count=10000);assert u.reg_read(UC_ARM64_REG_PC)==stop;assert calls==['DisconnectController']
  result=u.reg_read(UC_ARM64_REG_X0);assert result==status
  kept=struct.unpack('<Q',u.mem_read(base+0x14400,8))[0];mode=struct.unpack('<I',u.mem_read(base+0x144ac,4))[0]
  assert (kept,mode)==((handle,1) if status else (0,0x10000))
  rows.append({'base':hex(base),'disconnectStatus':hex(status),'returnedStatus':hex(result),'hostOwnershipPreservedOnFailure':bool(status)})
print(json.dumps({'status':'PASS','scope':__doc__,'cases':rows},indent=2))

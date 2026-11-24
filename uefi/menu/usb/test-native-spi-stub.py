"""Execute every method in the retained SPI protocol without mapping hardware.
Evidence for this exact image only; integer3 is not assigned an invented enum.
"""
from pathlib import Path
import argparse,struct,hashlib,json,uuid
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_MEM_WRITE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('image',type=Path);a=p.parse_args();b=a.image.read_bytes();pin='ec3b692eb16eee1c8811e2c661c1b32bb6999f50c1d580eb1ea42ad90828cfb5';assert hashlib.sha256(b).hexdigest()==pin
assert struct.unpack_from('<Q',b,0x50b8)[0]==0x10000
methods=struct.unpack_from('<QQQ',b,0x50c0);rows=[]
regs=[UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4,UC_ARM64_REG_X5,UC_ARM64_REG_X6,UC_ARM64_REG_X7]
for base in (0x40000000,0x140000000):
 for index,rva in enumerate(methods):
  assert b[rva:rva+8]==bytes.fromhex('60008052c0035fd6')
  for pattern in (0,0x12345678,0xffffffffffffffff):
   u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x10000);u.mem_write(base,b);writes=[]
   u.hook_add(UC_HOOK_MEM_WRITE,lambda uc,kind,addr,size,val,data:writes.append((addr,size,val)))
   for reg in regs:u.reg_write(reg,pattern)
   stop=base+0xf000;u.reg_write(UC_ARM64_REG_LR,stop);u.emu_start(base+rva,stop,count=4)
   assert u.reg_read(UC_ARM64_REG_PC)==stop and u.reg_read(UC_ARM64_REG_X0)==3 and not writes
   assert all(u.reg_read(reg)==pattern for reg in regs[1:])
   rows.append({'base':hex(base),'slot':index+1,'methodRva':hex(rva),'inputPattern':hex(pattern),'result':3,'memoryWrites':0})
print(json.dumps({'status':'PASS','scope':__doc__,'nativeSHA256':pin,'cases':rows},indent=2))

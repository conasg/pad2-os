#!/usr/bin/env python3
"""Execute native configuration publication after PE relocation; no MMIO."""
import argparse,hashlib,json,struct
from pathlib import Path
import pefile
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('image',type=Path);a=p.parse_args();raw=a.image.read_bytes()
assert hashlib.sha256(raw).hexdigest()=='6190e6a453d74fd4eb2bdc36aa1bfd78aa0f33d87c099deb494ed453f9b4ce70'
results=[]
for base in [0x40000000,0x80000000,0x140000000]:
 pe=pefile.PE(data=raw);pe.relocate_image(base);b=pe.get_memory_mapped_image()
 u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x20000);u.mem_write(base,b)
 u.reg_write(UC_ARM64_REG_X0,base+0x10000);u.reg_write(UC_ARM64_REG_LR,base+0x18000)
 u.reg_write(UC_ARM64_REG_SP,base+0x1f000);u.emu_start(base+0x3b28,base+0x18000,count=100)
 assert u.reg_read(UC_ARM64_REG_PC)==base+0x18000
 def q(o):return struct.unpack('<Q',u.mem_read(base+o,8))[0]
 assert q(0x10000)==base+0x71f0 and q(0x7210)==base+0x71f0 and q(0x7208)==base+0x7160
 assert bytes(u.mem_read(base+0x7202,1))==b'\2'
 assert bytes(u.mem_read(base+0x7177,1))==b'\0'
 results.append({'base':hex(base),'config':hex(q(0x10000)),'bus':hex(q(0x7208)),'buses':2,'dynamicMapping':False})
print(json.dumps({'status':'PASS','scope':__doc__,'cases':results},indent=2))

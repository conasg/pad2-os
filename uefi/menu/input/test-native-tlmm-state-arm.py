#!/usr/bin/env python3
"""Replay internal native HAL configuration read/write against simulated registers.

No public ABI or live bank routing is asserted. Register pages are emulator RAM.
This checks whether the internal getter alone preserves a complete pin state.
"""
import argparse,hashlib,json,struct
from pathlib import Path
import pefile
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_MEM_READ,UC_HOOK_MEM_WRITE,UC_MEM_READ,UC_MEM_WRITE
from unicorn.arm64_const import UC_ARM64_REG_PC,UC_ARM64_REG_SP,UC_ARM64_REG_LR,UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3
SHA='883bd3b3dcc4a6b59c0a37c4af5ea30faed829190e788c5dd119adae676f5349'

def run(image,base):
    pe=pefile.PE(data=image);pe.relocate_image(base)
    u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x40000);u.mem_write(base,pe.get_memory_mapped_image())
    reg=0x20130000;u.mem_map(reg,0x1000)
    # Native descriptor uses 32-bit bus base and stride, even with a >4GiB image.
    u.mem_write(base+0x20004,struct.pack('<II',0x20000000,0x1000))
    seen=[]
    def access(uc,kind,addr,size,value,data):
        if reg<=addr<reg+0x1000:seen.append((kind,addr,size))
    u.hook_add(UC_HOOK_MEM_READ|UC_HOOK_MEM_WRITE,access)
    def call(rva):
        for r,v in [(UC_ARM64_REG_SP,base+0x2f000),(UC_ARM64_REG_LR,base+0x30000),
                    (UC_ARM64_REG_X0,base+0x20000),(UC_ARM64_REG_X1,0x100000),
                    (UC_ARM64_REG_X2,48)]:u.reg_write(r,v)
        u.emu_start(base+rva,base+0x30000,count=1000)
        assert u.reg_read(UC_ARM64_REG_PC)==base+0x30000
    samples=0;changed_egpio=0;collisions=0
    for drive in range(8):
      for pull in range(4):
       for mux in [0,1,2,10,15]:
        for oe in [0,1]:
         for present in [0,1]:
          outputs=[]
          for egpio in [0,1]:
             raw=pull|(mux<<2)|(drive<<6)|(oe<<9)|(egpio<<12)|(present<<11)
             u.mem_write(reg,struct.pack('<II',raw,0x2468ace2))
             u.mem_write(base+0x23000,struct.pack('<I',0))
             u.reg_write(UC_ARM64_REG_X3,base+0x23000);seen.clear();call(0x40b0)
             assert seen==[(UC_MEM_READ,reg,4)],seen  # Unicorn UC_MEM_READ
             encoded=struct.unpack('<I',u.mem_read(base+0x23000,4))[0]
             expected=mux|(oe<<4)|(pull<<5)|((drive+1)*200<<7)
             assert encoded==expected,(raw,encoded,expected)
             outputs.append(encoded)
             assert struct.unpack('<I',u.mem_read(reg,4))[0]==raw
             # The native legacy writer receives that getter result unchanged.
             u.reg_write(UC_ARM64_REG_X3,encoded);seen.clear();call(0x3fa0)
             after,io=struct.unpack('<II',u.mem_read(reg,8))
             assert io==0x2468ace2
             assert (after&0x3ff)==(raw&0x3ff)
             assert (after&(1<<12))==(present<<12)
             if egpio!=present:changed_egpio+=1
             assert seen==[(UC_MEM_READ,reg,4),(UC_MEM_WRITE,reg,4)],seen
             samples+=1
          assert outputs[0]==outputs[1];collisions+=1
    return {'image_base':hex(base),'roundtrip_cases':samples,
            'pairs_with_different_egpio_same_encoding':collisions,
            'roundtrips_changing_egpio_enable':changed_egpio,
            'simulated_register':hex(reg)}

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('image',type=Path);a=p.parse_args()
    b=a.image.read_bytes();assert hashlib.sha256(b).hexdigest()==SHA
    cases=[run(b,base) for base in [0x40000000,0x80000000,0x140000000]]
    print(json.dumps({'status':'PASS','scope':__doc__,'image_sha256':SHA,'results':cases},indent=2))
if __name__=='__main__':main()

#!/usr/bin/env python3
"""Replay retained stock shutdown's Type-C packet fragment, not whole shutdown.
Real ARM64 instructions build the packet at two text bases and both soccp
settings. Kernel transport and the pre-established global pointer are modeled.
This does not prove PMIC effects or that this request prevents USB wake.
"""
import argparse, hashlib, json, struct
from pathlib import Path
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X20, UC_ARM64_REG_SP
p=argparse.ArgumentParser();p.add_argument('module',type=Path);a=p.parse_args()
b=a.module.read_bytes();digest=hashlib.sha256(b).hexdigest()
assert digest=='d08e450e8d793ae26b8048c80fca33a61dc79212e7c0286f45a5fb2919577c8f'
sections=[struct.unpack_from('<IIQQQQIIQQ',b,struct.unpack_from('<Q',b,40)[0]+i*64) for i in range(struct.unpack_from('<H',b,60)[0])]
symtab=next(s for s in sections if s[1]==2);strtab=sections[symtab[6]];strings=b[strtab[4]:strtab[4]+strtab[5]]
symbols={}
for at in range(symtab[4],symtab[4]+symtab[5],24):
 n,info,other,idx,val,size=struct.unpack_from('<IBBHQQ',b,at)
 name=strings[n:strings.find(b'\0',n)].decode()
 if name:symbols[name]=(idx,val,size)
fn=symbols['battery_chg_shutdown'];assert fn[1:]==(0x1d2538,0x348)
assert symbols['battery_chg_write'][1]==0x1d0c90
section=sections[fn[0]];text=b[section[4]:section[4]+section[5]]
rows=[]
for base in (0x40000000,0x140000000):
 for soccp in (0,1):
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x300000);u.mem_write(base,text)
  u.mem_map(0x60000000,0x10000);u.mem_map(0x70000000,0x10000)
  context=0x60001000;u.mem_write(0x60000000,struct.pack('<Q',context))
  u.mem_write(context+0x1747,bytes([soccp]))
  u.mem_write(context+0x110,struct.pack('<I',0x300));u.mem_write(context+0x2a0,struct.pack('<I',0x33))
  u.reg_write(UC_ARM64_REG_X20,0x60000000);u.reg_write(UC_ARM64_REG_SP,0x70008000)
  packets=[]
  def capture(uc,pc,size,data):
   if pc==base+0x1d0c90:
    assert uc.reg_read(UC_ARM64_REG_X0)==context
    assert uc.reg_read(UC_ARM64_REG_X2)==24
    packets.append(list(struct.unpack('<6I',uc.mem_read(uc.reg_read(UC_ARM64_REG_X1),24))))
    uc.emu_stop()
  u.hook_add(UC_HOOK_CODE,capture)
  u.emu_start(base+0x1d25a0,base+0x1d262c,count=64)
  expected=[0x800a,1,0x300 if soccp else 0x33,0,0x11 if soccp else 0x16,0]
  assert packets==[expected],(hex(base),soccp,packets)
  rows.append({'base':hex(base),'soccp':soccp,'packet':packets[0]})
print(json.dumps({'status':'PASS','scope':__doc__,'moduleSHA256':digest,'cases':rows},indent=2))

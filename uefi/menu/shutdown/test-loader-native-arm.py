#!/usr/bin/env python3
"""Original NPA query and PIL sequencing instructions; modeled external boundaries."""
import argparse,json,struct,hashlib
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('--pil',type=Path,required=True);p.add_argument('--npa',type=Path,required=True);a=p.parse_args();results=[]
for base in (0x40000000,0x80000000):
 for exists,definition in [(False,False),(True,False),(True,True)]:
  b=a.npa.read_bytes();u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,b)
  def q(o,v):u.mem_write(base+o,struct.pack('<Q',v))
  q(0x119f8,base+0x50000 if exists else 0);q(0x50010,base+0x51000);q(0x50018,base+0x52000);q(0x52000,base+0x53000 if definition else 0)
  u.mem_write(base+0x51000,b'/vcs/vdd_lpi_mx\0');u.mem_write(base+0x54000,b'/vcs/vdd_lpi_mx\0')
  def stop(uc,pc,size,data):
   if pc==base+0x70000:u.emu_stop()
  u.hook_add(UC_HOOK_CODE,stop);u.reg_write(UC_ARM64_REG_X0,base+0x54000);u.reg_write(UC_ARM64_REG_X1,base+0x55000)
  u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x70000)
  u.emu_start(base+0x163c,base+0x70004,count=10000)
  assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000 and u.reg_read(UC_ARM64_REG_X0)==0
  pointer=struct.unpack('<Q',u.mem_read(base+0x55000,8))[0];assert bool(pointer)==(exists and definition)
  results.append({'test':'NPA query handle','base':hex(base),'exists':exists,'defined':definition,'handlePresent':bool(pointer)})
 for scenario in ('explicit','recursive-repeat','dtb-fails','adsp-fails'):
  b=a.pil.read_bytes();assert hashlib.sha256(b).hexdigest()=='83ad0edd3ee21ee20be2f275d6e32d7fd52b1080cee0b1dd1795a3cd604eb7b3'
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,b)
  dtb,adsp=base+0x50000,base+0x51000
  u.mem_write(dtb,struct.pack('<Q',1));u.mem_write(adsp,struct.pack('<Q',1));calls=[];done=set()
  if scenario=='recursive-repeat':u.mem_write(adsp+372,'FULL_ADSP_DTB\0'.encode('utf-16le'))
  def ret(v=0):u.reg_write(UC_ARM64_REG_X0,v);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
  def hook(uc,pc,size,data):
   if pc==base+0x70000:u.emu_stop();return
   if pc==base+0xae5c:ret(int(any(u.mem_read(u.reg_read(UC_ARM64_REG_X0),2))))
   elif pc==base+0x4294:ret(dtb)
   elif pc==base+0x9210:ret()
   elif pc==base+0x1880:
    c=u.reg_read(UC_ARM64_REG_X0);assert c in (dtb,adsp);calls.append('DTB' if c==dtb else 'ADSP')
    if c in done:ret(9)
    elif scenario=='dtb-fails' and c==dtb or scenario=='adsp-fails' and c==adsp:ret(7)
    else:done.add(c);ret()
  u.hook_add(UC_HOOK_CODE,hook)
  statuses=[]
  for c in (dtb,adsp):
   u.reg_write(UC_ARM64_REG_X0,c);u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x70000)
   u.emu_start(base+0x1774,base+0x70004,count=10000);assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000
   status=u.reg_read(UC_ARM64_REG_X0);statuses.append(status)
   if status:break
  assert (statuses==[0,0])==(scenario=='explicit')
  assert calls==(['DTB','DTB'] if scenario=='recursive-repeat' else ['DTB'] if scenario=='dtb-fails' else ['DTB','ADSP'])
  results.append({'test':'PIL explicit dependency ordering','base':hex(base),'scenario':scenario,'loads':calls,'statuses':[hex(s) for s in statuses]})
print(json.dumps({'status':'PASS','scope':'Actual NPA lookup and PIL recursion/wrapper instructions; resource list, load body and string/lookup/log boundaries modeled. No hardware access.','npaSHA256':hashlib.sha256(a.npa.read_bytes()).hexdigest(),'pilSHA256':hashlib.sha256(a.pil.read_bytes()).hexdigest(),'cases':results},indent=2))

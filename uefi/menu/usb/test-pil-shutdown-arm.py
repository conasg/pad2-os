#!/usr/bin/env python3
"""Original PIL shutdown behavior, including native error-propagation limitations.
EFI locks, proxy and SCM are modeled boundaries. No remote subsystem is touched.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('image',type=Path);a=p.parse_args();blob=a.image.read_bytes();assert hashlib.sha256(blob).hexdigest()=='83ad0edd3ee21ee20be2f275d6e32d7fd52b1080cee0b1dd1795a3cd604eb7b3';rows=[];ERR=1<<63
for base in (0x40000000,0x140000000):
 for mode in ('success','scm-retry','scm-fails','pre-proxy-fails','post-proxy-fails','auth-only'):
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,blob)
  pe=struct.unpack_from('<I',blob,60)[0];opt=pe+24;rva,n=struct.unpack_from('<II',blob,opt+112+5*8);off=rva
  while off<rva+n:
   page,sz=struct.unpack_from('<II',blob,off)
   for at in range(off+8,off+sz,2):
    ent=struct.unpack_from('<H',blob,at)[0]
    if ent>>12:
     assert ent>>12==10;p=page+(ent&4095);u.mem_write(base+p,struct.pack('<Q',struct.unpack_from('<Q',blob,p)[0]+base))
   off+=sz
  def q(o,v):u.mem_write(base+o,struct.pack('<Q',v))
  def w(o,v):u.mem_write(base+o,struct.pack('<I',v))
  def reg(r):return u.reg_read(r)
  def ret(v=0):u.reg_write(UC_ARM64_REG_X0,v);u.reg_write(UC_ARM64_REG_PC,reg(UC_ARM64_REG_LR))
  cfg=base+0x50000;priv=base+0x51000;events=[];calls=0;stalls=0
  w(0x18494,1);q(0x18498,cfg);q(0x184a0,priv);w(0x50008,2);w(0x500ec,1);w(0x5102c,1)
  if mode=='auth-only':u.mem_write(cfg+257,b'\1')
  q(0x1d288,base+0x52000);q(0x52000+31*8,base+0x60000)
  def hook(uc,pc,size,data):
   global calls,stalls
   if pc==base+0xbec4:u.mem_write(reg(UC_ARM64_REG_X1),struct.pack('<Q',0x1234));ret()
   elif pc==base+0xbf80:assert reg(UC_ARM64_REG_X0)==0x1234;events.append('lock');ret()
   elif pc==base+0xbfb4:assert reg(UC_ARM64_REG_X0)==0x1234;events.append('unlock');ret()
   elif pc==base+0x4e34:
    event=reg(UC_ARM64_REG_X1);events.append('proxy-'+str(event));ret(ERR|7 if mode==('pre-proxy-fails' if event==8 else 'post-proxy-fails') else 0)
   elif pc==base+0x25b0:
    assert reg(UC_ARM64_REG_X0)==base+0x18498 and reg(UC_ARM64_REG_X1)==0x02000206 and reg(UC_ARM64_REG_X2)==1 and reg(UC_ARM64_REG_X3)==1
    calls+=1;ret(ERR|7 if mode=='scm-fails' or mode=='scm-retry' and calls==1 else 0)
   elif pc==base+0x60000:assert reg(UC_ARM64_REG_X0)==5000;stalls+=1;ret()
   elif pc==base+0x9210:ret()
   elif pc==base+0x9310:raise AssertionError('unexpected native ASSERT')
  u.hook_add(UC_HOOK_CODE,hook);u.reg_write(UC_ARM64_REG_X0,1);u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x70000)
  u.emu_start(base+0x17b4,base+0x70000,count=300000);assert reg(UC_ARM64_REG_PC)==base+0x70000
  status=reg(UC_ARM64_REG_X0);running=struct.unpack('<I',u.mem_read(priv+44,4))[0]
  failed=mode in ('scm-fails','auth-only');assert bool(status)==failed and running==int(failed),(mode,hex(status),running)
  assert calls==(50 if mode=='scm-fails' else 2 if mode=='scm-retry' else 0 if mode=='auth-only' else 1)
  assert stalls==(50 if mode=='scm-fails' else 1 if mode=='scm-retry' else 0)
  assert events==(['lock','unlock'] if mode=='auth-only' else ['lock','proxy-8']+([] if mode=='scm-fails' else ['proxy-16'])+['unlock'])
  rows.append({'base':hex(base),'case':mode,'status':hex(status),'running':running,'scmCalls':calls,'stalls':stalls,'events':events})
print(json.dumps({'status':'PASS','scope':__doc__,'finding':'Native PIL ignores pre-shutdown proxy failure and truncates post-shutdown proxy failure: wrapper success is not sufficient cleanup evidence. Candidate guard MUST NOT be integrated without observing proxy results independently.','cases':rows},indent=2))

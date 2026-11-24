"""Run actual native PILProxy event1/event2 with SSR unavailable.
Resource votes/ChipInfo/Boot Services boundaries modeled; ownership shim executes.
"""
import argparse,json,struct,hashlib
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('directory',type=Path);a=p.parse_args();b=(a.directory/'PILProxyDxe.usb-guard.efi').read_bytes();m=json.loads((a.directory/'manifest.json').read_text());assert hashlib.sha256(b).hexdigest()=='f708fc82cfc97365320bd1b13ff5944b0133d68f6dba19a55df501632b27ae70';rows=[];E=1<<63
for base in (0x40000000,0x140000000):
 for mode in ('ssr-not-found','ssr-error','create-error','set-error'):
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
  def arg(i):return u.reg_read(UC_ARM64_REG_X0+i)
  def ret(v=0):u.reg_write(UC_ARM64_REG_X0,v);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
  q(0x86b0,base+0x50000);q(0x50140,base+0x60000);q(0x50050,base+0x60004);q(0x50058,base+0x60008);q(0x50070,base+0x6000c)
  w(0x8158,1);q(0x82b0+80,base+0x55000);w(0x55000,3);w(0x55004,3);events=[];ctx=base+0x82b0
  def hook(uc,pc,n,data):
   if pc==base+0x1898:assert arg(0)==5;ret()
   elif pc==base+0x1bc0:assert arg(0)==1;w(0x82b0,1);ret(ctx)
   elif pc==base+0x22e0:assert arg(0)==ctx and arg(1)==0;events.append('startup power vote');ret()
   elif pc==base+0x60000:
    assert arg(0)==base+0x80f8;u.mem_write(arg(2),bytes(8));events.append('SSR unavailable');ret(E|(7 if mode=='ssr-error' else 14))
   elif pc==base+0x48b8:events.append('debug-cookie absent');ret(E|14)
   elif pc==base+0x60004:
    assert [arg(i) for i in range(4)]==[0x80000200,8,base+0x14e4,ctx];u.mem_write(arg(4),struct.pack('<Q',0x1234));events.append('create owned timer');ret(E|7 if mode=='create-error' else 0)
   elif pc==base+0x60008:
    assert arg(0)==0x1234
    if arg(1)==2:assert arg(2)==60000000000;events.append('set timer');ret(E|7 if mode=='set-error' else 0)
    else:assert arg(1)==0;events.append('cancel timer');ret()
   elif pc==base+0x6000c:assert arg(0)==0x1234;events.append('close timer');ret()
   elif pc==base+0x491c:ret()
   elif pc==base+0x4a1c:raise AssertionError('native assertion')
  u.hook_add(UC_HOOK_CODE,hook)
  def run(pc,args=()):
   for i,v in enumerate(args):u.reg_write(UC_ARM64_REG_X0+i,v)
   u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0xf0000);u.emu_start(base+pc,base+0xf0000,count=10000);assert u.reg_read(UC_ARM64_REG_PC)==base+0xf0000;return u.reg_read(UC_ARM64_REG_X0)
  assert run(m['symbols']['usb_proxy_arm'])==0
  assert run(0x1858,[1,0])==0
  status=run(0x1858,[2,0]);assert bool(status)==(mode in ('create-error','set-error'))
  stop=run(m['symbols']['usb_proxy_stop_begin']);assert bool(stop)==(mode in ('create-error','set-error'))
  if not stop:assert events[-2:]==['cancel timer','close timer']
  rows.append({'base':hex(base),'case':mode,'events':events,'loadCallbackStatus':hex(status),'beginStopStatus':hex(stop)})
print(json.dumps({'status':'PASS','scope':__doc__,'cases':rows},indent=2))

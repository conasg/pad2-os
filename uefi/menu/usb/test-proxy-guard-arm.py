#!/usr/bin/env python3
"""Relocated native proxy timer/SSR trampolines and private ownership guards.
Boot Services and native resource-unvote boundaries are modeled. No hardware.
"""
import argparse,json,struct,hashlib
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('directory',type=Path);a=p.parse_args();m=json.loads((a.directory/'manifest.json').read_text());b=(a.directory/'PILProxyDxe.usb-guard.efi').read_bytes();assert hashlib.sha256(b).hexdigest()==m['outputSHA256'];rows=[];ERR=1<<63
for base in (0x40000000,0x140000000):
 for mode in ('normal','fired-first','ssr-only','create-error','set-error','cancel-error','close-error','duplicate-timer','wrong-create-type','duplicate-config','foreign-context','unarmed-forward','existing-config','ssr-before-stop'):
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,b)
  pe=struct.unpack_from('<I',b,60)[0];off,n=struct.unpack_from('<II',b,pe+24+112+5*8);end=off+n
  while off<end:
   page,sz=struct.unpack_from('<II',b,off)
   for at in range(off+8,off+sz,2):
    ent=struct.unpack_from('<H',b,at)[0]
    if ent>>12:
     assert ent>>12==10;pos=page+(ent&4095);u.mem_write(base+pos,struct.pack('<Q',struct.unpack_from('<Q',b,pos)[0]+base))
   off+=sz
  def q(o,v):u.mem_write(base+o,struct.pack('<Q',v))
  def w(o,v):u.mem_write(base+o,struct.pack('<I',v))
  def v(r):return u.reg_read(r)
  def ret(x=0):u.reg_write(UC_ARM64_REG_X0,x);u.reg_write(UC_ARM64_REG_PC,v(UC_ARM64_REG_LR))
  q(0x86b0,base+0x50000);q(0x50050,base+0x60000);q(0x50058,base+0x60004);q(0x50070,base+0x60008)
  ctx=base+0x82b0;foreign=ctx+96;events=[]
  def hook(uc,pc,size,data):
   if pc==base+0x60000:
    events.append('create');u.mem_write(v(UC_ARM64_REG_X4),struct.pack('<Q',0x1234));ret(ERR|7 if mode=='create-error' else 0)
   elif pc==base+0x60004:
    kind=v(UC_ARM64_REG_X1);assert v(UC_ARM64_REG_X0)==0x1234 and kind in (0,2);events.append('cancel' if kind==0 else 'set')
    ret(ERR|7 if mode==('cancel-error' if kind==0 else 'set-error') else 0)
   elif pc==base+0x60008:assert v(UC_ARM64_REG_X0)==0x1234;events.append('close');ret(ERR|7 if mode=='close-error' else 0)
   elif pc==base+0x24e0:assert v(UC_ARM64_REG_X0) in (ctx,foreign);events.append('unvote-'+str((v(UC_ARM64_REG_X0)-ctx)//96+1));ret()
   elif pc==base+0x491c:ret()
   elif pc==base+0x4a1c:raise AssertionError('native assert')
  u.hook_add(UC_HOOK_CODE,hook)
  def run(name,args=(),raw=False):
   for r,x in zip((UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4),args):u.reg_write(r,x)
   u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x70000)
   u.emu_start(base+(name if raw else m['symbols'][name]),base+0x70000,count=30000)
   assert v(UC_ARM64_REG_PC)==base+0x70000;return v(UC_ARM64_REG_X0)
  if mode=='existing-config':w(0x82b0,1);assert run('usb_proxy_arm')==ERR|20;assert not events;rows.append({'base':hex(base),'case':mode,'events':events});continue
  if mode!='unarmed-forward':assert run('usb_proxy_arm')==0 and run('usb_proxy_arm')==ERR|15
  w(0x82b0,1);w(0x82b0+88,0)
  if mode=='unarmed-forward':
   assert run(0x14e4,[0x1234,ctx],True)==0;assert run(0x1538,[4,ctx],True)==0;assert events==['unvote-1','close','unvote-1'];rows.append({'base':hex(base),'case':mode,'events':events});continue
  if mode=='foreign-context':w(0x82b0+96,2)
  if mode not in ('ssr-only','duplicate-config','ssr-before-stop'):
   c=foreign if mode=='foreign-context' else ctx;typ=0x200 if mode=='wrong-create-type' else 0x80000200
   created=run('usb_proxy_create_event',[typ,8,base+0x14e4,c,base+0x55000]);assert bool(created)==(mode=='create-error')
   if mode not in ('create-error','wrong-create-type','foreign-context'):run('usb_proxy_set_timer',[0x1234,2,60000000])
   if mode=='duplicate-timer':run('usb_proxy_create_event',[0x80000200,8,base+0x14e4,ctx,base+0x55000])
  if mode=='duplicate-config':w(0x82b0+96,1)
  if mode=='fired-first':assert run(0x14e4,[0x1234,ctx],True)==0
  if mode=='ssr-before-stop':assert run(0x1538,[4,ctx],True)==0
  stopped=run('usb_proxy_stop_begin');failure=mode in ('create-error','set-error','cancel-error','close-error','duplicate-timer','wrong-create-type','duplicate-config');assert bool(stopped)==failure,(mode,hex(stopped))
  prior=list(events)
  if not failure or mode in ('cancel-error','close-error'):
   # Even queued late callbacks must not release resources a second time.
   assert run(0x14e4,[0x1234,ctx],True)==0;assert run(0x1538,[4,ctx],True)==0;assert events==prior
  if mode=='foreign-context':assert run(0x1538,[4,foreign],True)==0;assert events==prior+['unvote-2']
  if mode=='normal':assert events==['create','set','cancel','close']
  if mode=='fired-first':assert events==['create','set','unvote-1','close']
  if mode=='ssr-only':assert events==[]
  rows.append({'base':hex(base),'case':mode,'stopStatus':hex(stopped),'events':events})
print(json.dumps({'status':'PASS','scope':__doc__,'imageSHA256':m['outputSHA256'],'cases':rows},indent=2))

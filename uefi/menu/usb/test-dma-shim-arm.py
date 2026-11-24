#!/usr/bin/env python3
"""Replay exact relocated native PCI map/unmap plus appended DMA policy.
Bounce buffers are cached after unmap (no free; >=16 pages); eviction is host-tested.
Native allocator/free boundaries modeled; original common map actually runs.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('directory',type=Path);a=p.parse_args();m=json.loads((a.directory/'manifest.json').read_text());blob=(a.directory/'XhciPciEmulationDxe.dma-bounce.efi').read_bytes();assert hashlib.sha256(blob).hexdigest()==m['outputSHA256'];ERR=1<<63;rows=[]
for base in [0x40000000,0x140000000]:
 for mode in ['read','write','short','zero','overflow','invalid-op','allocation-error','null-allocation','unaligned-allocation','free-error','foreign-owner','unknown-token','double-unmap','stale-token','common','original-map']:
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,blob)
  pe=struct.unpack_from('<I',blob,60)[0];opt=pe+24;rr,nn=struct.unpack_from('<II',blob,opt+112+5*8);at=rr
  while at<rr+nn:
   page,n=struct.unpack_from('<II',blob,at);assert n>=8
   for off in range(at+8,at+n,2):
    entry=struct.unpack_from('<H',blob,off)[0]
    if entry>>12:assert entry>>12==10;where=page+(entry&4095);u.mem_write(base+where,struct.pack('<Q',struct.unpack_from('<Q',blob,where)[0]+base))
   at+=n
  def q(at,v):u.mem_write(base+at,struct.pack('<Q',v))
  def get(at):return struct.unpack('<Q',u.mem_read(base+at,8))[0]
  def v(i):return u.reg_read(UC_ARM64_REG_X0+i)
  def ret(value=0):u.reg_write(UC_ARM64_REG_X0,value);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
  allocations=frees=0
  def hook(uc,pc,size,data):
   global allocations,frees
   if pc==base+0x1e5c:
    allocations+=1;assert [v(i) for i in [0,1,2,3,5]]==[base+0x50000,0,4,16,0]
    if mode=='allocation-error':ret(ERR|9);return
    ptr=0 if mode=='null-allocation' else base+0x70001 if mode=='unaligned-allocation' else base+0x70000
    u.mem_write(v(4),struct.pack('<Q',ptr));ret()
   elif pc==base+0x1eb4:
    frees+=1;assert [v(i) for i in range(3)]==[base+0x50000,1,base+0x70000];ret(ERR|7 if mode=='free-error' else 0)
  u.hook_add(UC_HOOK_CODE,hook)
  def run(pc,args):
   for i,x in enumerate(args):u.reg_write(UC_ARM64_REG_X0+i,x)
   u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x90000);u.emu_start(pc,base+0x90000,count=200000);assert u.reg_read(UC_ARM64_REG_PC)==base+0x90000;return v(0)
  mapfn=get(0x8170);unmapfn=get(0x8178);assert mapfn==base+m['symbols']['usb_dma_map'] and unmapfn==base+m['symbols']['usb_dma_unmap']
  original=b'\xa5'*18;u.mem_write(base+0x60008,original);q(0x61000,0 if mode=='zero' else (1<<64)-1 if mode=='overflow' else 18);q(0x61008,0x112233);q(0x61010,0x445566)
  op=0 if mode=='read' else 2 if mode=='common' else 3 if mode=='invalid-op' else 1
  status=run(base+0x1e1c if mode=='original-map' else mapfn,[base+0x50000,op,base+0x60008,base+0x61000,base+0x61008,base+0x61010])
  if mode in ['common','original-map']:
   assert status==0 and get(0x61008)==base+0x60008 and get(0x61010)==0 and allocations==frees==0
  elif mode in ['zero','overflow','invalid-op','allocation-error','null-allocation','unaligned-allocation']:
   assert status and get(0x61008)==0x112233 and get(0x61010)==0x445566 and not frees
   assert allocations==(mode in ['allocation-error','null-allocation','unaligned-allocation'])
  else:
   assert status==0 and get(0x61008)==base+0x70000 and get(0x61010)!=0 and allocations==1
   token=get(0x61010);assert u.mem_read(base+0x70000,18)==original
   descriptor=bytes([18,1,0,2,0,0,0,64]);u.mem_write(base+0x70000,descriptor if mode=='short' else descriptor+b'\x42'*10);assert u.mem_read(base+0x60008,18)==original
   if mode=='foreign-owner':assert run(unmapfn,[base+0x50008,token])==ERR|2 and not frees
   if mode=='unknown-token':assert run(unmapfn,[base+0x50000,0xbad])==ERR|2 and not frees
   result=run(unmapfn,[base+0x50000,token]);assert result==0 and frees==0  # cached, never freed on unmap
   expected=original if mode=='read' else descriptor+(b'\xa5'*10 if mode=='short' else b'\x42'*10);assert u.mem_read(base+0x60008,18)==expected
   if mode=='double-unmap':assert run(unmapfn,[base+0x50000,token])==ERR|2 and frees==0
   if mode=='stale-token':
    assert not run(mapfn,[base+0x50000,1,base+0x60008,base+0x61000,base+0x61008,base+0x61010]);new=get(0x61010);assert new!=token and allocations==1 and get(0x61008)==base+0x70000  # reused bounce
    assert run(unmapfn,[base+0x50000,token])==ERR|2 and frees==0;assert not run(unmapfn,[base+0x50000,new]) and frees==0
  q(0x61ff8,0x123456);q(0x62040,0xabcdef);assert not run(base+m['symbols']['usb_dma_diagnostics'],[base+0x62000]);diag=struct.unpack('<8Q',u.mem_read(base+0x62000,64));assert diag[0]==0x50414432444d4131 and diag[3]==0 and diag[4]==(mode in ['null-allocation','unaligned-allocation']);assert get(0x61ff8)==0x123456 and get(0x62040)==0xabcdef
  rows.append({'base':hex(base),'case':mode,'status':hex(status),'allocations':allocations,'frees':frees,'diagnostics':list(diag)})
print(json.dumps({'status':'PASS','scope':__doc__,'sha256':m['outputSHA256'],'cases':rows},indent=2))

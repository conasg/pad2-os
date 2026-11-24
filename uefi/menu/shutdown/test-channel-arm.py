#!/usr/bin/env python3
"""Execute patched ARM code; mocks do not qualify hardware transport behavior."""
import argparse,json,struct
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('directory',type=Path);a=p.parse_args()
def machine(base,image):
 u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x80000);u.mem_write(base,image)
 u.reg_write(UC_ARM64_REG_SP,base+0x7f000);u.reg_write(UC_ARM64_REG_LR,base+0x70000)
 def q(off,v):u.mem_write(base+off,struct.pack('<Q',v))
 def ret(v=0):u.reg_write(UC_ARM64_REG_X0,v);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
 return u,q,ret
ERR=lambda n:(1<<63)|n
results=[]
for base in (0x40000000,0x80000000):
 for case in ['success','missing','registererror','linktimeout','linkstale','openerror','channeltimeout','channelstale','delayed150','delayed300','delayed1000']:
  u,q,ret=machine(base,(a.directory/'PmicGlinkDxe.shutdown-test.efi').read_bytes())
  # Apply native PE relocations as the loader does (adapter uses PC-relative RVAs).
  image=(a.directory/'PmicGlinkDxe.shutdown-test.efi').read_bytes();pos=0xc000
  while pos+8<=0xd000:
   page,size=struct.unpack_from('<II',image,pos)
   if not size:break
   for at in range(pos+8,pos+size,2):
    entry=struct.unpack_from('<H',image,at)[0]
    if entry>>12==10:
     rva=page+(entry&4095);q(rva,struct.unpack_from('<Q',image,rva)[0]+base)
   pos+=size
  q(0xb6e8,base+0x40000)
  funcs={'locate':0x60000,'register':0x60004,'linkpoll':0x60008,'open':0x6000c,'poll':0x60010,'wait':0x60014}
  q(0x40000+40*8,base+funcs['locate']);q(0x40000+31*8,base+funcs['wait'])
  for i,name in [(1,'register'),(15,'linkpoll'),(3,'open'),(16,'poll')]:q(0x41000+i*8,base+funcs[name])
  counts={k:0 for k in funcs}
  def i32(ptr,v):u.mem_write(ptr,struct.pack('<i',v))
  def hook(uc,pc,size,unused):
   if pc==base+0x70000:u.emu_stop();return
   if pc==base+0x86f8:
    u.mem_write(u.reg_read(UC_ARM64_REG_X0),bytes(u.reg_read(UC_ARM64_REG_X2)));ret();return
   if pc in (base+0x7110,base+0x5bd0):ret();return
   name=next((k for k,v in funcs.items() if pc==base+v),None)
   if name is None:return
   counts[name]+=1
   if name=='locate':
    if case=='missing':ret(ERR(14));return
    u.mem_write(u.reg_read(UC_ARM64_REG_X2),struct.pack('<Q',base+0x41000));ret()
   elif name=='register':
    q(0xb3e8,base+0x42000);i32(u.reg_read(UC_ARM64_REG_X2),0);ret(ERR(7) if case=='registererror' else 0)
   elif name=='linkpoll':
    stale=case=='linkstale';up=case!='linktimeout' and counts['linkpoll']>=(int(case[7:]) if case.startswith('delayed') else 1)
    u.mem_write(base+0xb270,bytes([up]));i32(u.reg_read(UC_ARM64_REG_X1),int(not up));i32(u.reg_read(UC_ARM64_REG_X2),int(stale));ret(ERR(7) if stale else 0)
   elif name=='open':
    u.mem_write(u.reg_read(UC_ARM64_REG_X1),struct.pack('<Q',base+0x43000));i32(u.reg_read(UC_ARM64_REG_X2),0);ret(ERR(7) if case=='openerror' else 0)
   elif name=='poll':
    stale=case=='channelstale';up=case!='channeltimeout' and counts['poll']>=(int(case[7:]) if case.startswith('delayed') else 1)
    u.mem_write(base+0xb271,bytes([up]));i32(u.reg_read(UC_ARM64_REG_X1),int(stale));ret(ERR(7) if stale else 0)
   else:ret()
  u.hook_add(UC_HOOK_CODE,hook);u.emu_start(base+0x2440,base+0x70004,count=200000)
  assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000,(case,'unbounded')
  status=u.reg_read(UC_ARM64_REG_X0);assert (status==0)==(case=='success' or case.startswith('delayed')),(case,hex(status))
  assert counts['linkpoll']<=1000 and counts['poll']<=1000
  if case in ['linktimeout','linkstale']:assert counts['linkpoll']==1000 and counts['open']==0
  if case in ['channeltimeout','channelstale']:assert counts['poll']==1000
  if case.startswith('delayed'):assert counts['linkpoll']==counts['poll']==int(case[7:])
  assert u.reg_read(UC_ARM64_REG_SP)==base+0x7f000
  results.append({'part':'pmic-init','base':hex(base),'case':case,'status':hex(status),'calls':counts})
 for case in ['entry','missing','null','smemerror','installerror','config','duplicate','absent','too-many','configerror','badedge','localmissing']:
  u,q,ret=machine(base,(a.directory/'GLinkDxe.shutdown-only.efi').read_bytes())
  symbols=json.loads((a.directory/'channel-report.json').read_text())['symbols']
  q(0xd5c0,base+0x45000)
  q(0x45000+136,base+0x6078)
  for off in (160,168,208,224,232,240,248):q(0x45000+off,base+0x46000)
  u.mem_write(base+0x45000+264,struct.pack('<I',0x4000))
  q(0xd3a8,base+0x40000);q(0x40000+40*8,base+0x60000);q(0x40000+41*8,base+0x60004)
  counts={'locate':0,'core':0,'smem':0,'install':0};cfg=case in ['config','duplicate','absent','too-many','configerror','badedge']
  names=['mpss','lpass','spss'] if case!='duplicate' else ['lpass','lpass','spss']
  if case=='absent':names=['mpss','spss','slpi']
  for i,name in enumerate(names):
   u.mem_write(base+0x42000+i*56+8,struct.pack('<IIIII',2,0x4000,0x1000,4 if case=='badedge' else 3,0))
   q(0x42000+i*56,base+0x43000+i*16);u.mem_write(base+0x43000+i*16,name.encode()+b'\0')
  q(0xd5e0,base+0x42000);u.mem_write(base+0xd5e8,struct.pack('<I',15 if case=='too-many' else len(names)))
  def hook(uc,pc,size,unused):
   if pc==base+0x70000:u.emu_stop();return
   assert pc!=base+0x80a4,'unrelated QMP init'
   if pc==base+0x60000:
    counts['locate']+=1
    if case=='missing' and counts['locate']==2:ret(ERR(14));return
    u.mem_write(u.reg_read(UC_ARM64_REG_X2),struct.pack('<Q',0 if case=='null' else base+0x44000));ret()
   elif pc==base+0x60004:counts['install']+=1;ret(ERR(7) if case=='installerror' else 0)
   elif pc==base+0x3bc8:counts['core']+=1;ret()
   elif pc==base+0x69c4:
    counts['smem']+=1;u.mem_write(base+0xd5e8,struct.pack('<I',1))
    if case=='localmissing':q(0x45000+208,0)
    ret(1 if case=='smemerror' else 0)
   elif pc==base+0x6fa4:ret(1 if case=='configerror' else 0)
  u.hook_add(UC_HOOK_CODE,hook);entry=symbols['gl_lpass_config'] if cfg else 0x1438
  u.emu_start(base+entry,base+0x70004,count=20000)
  assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000
  status=u.reg_read(UC_ARM64_REG_X0);assert (status==0)==(case in ['entry','config']),(case,hex(status))
  if case in ['missing','null']:assert counts['core']==counts['smem']==counts['install']==0
  if case in ['smemerror','localmissing']:assert counts['install']==0
  if case=='config':
   assert struct.unpack('<I',u.mem_read(base+0xd5e8,4))[0]==1
   name=struct.unpack('<Q',u.mem_read(base+0x42000,8))[0];assert bytes(u.mem_read(name,6))==b'lpass\0'
  assert u.reg_read(UC_ARM64_REG_SP)==base+0x7f000
  results.append({'part':'glink-entry','base':hex(base),'case':case,'status':hex(status),'calls':counts})
for base in (0x40000000,0x80000000):
 for kind,phase,native in [('register',5,0x1564),('link_poll',6,0x183c),('open',7,0x15d4),('channel_poll',8,0x1874)]:
  for failure in [False,True]:
   u,q,ret=machine(base,(a.directory/'GLinkDxe.shutdown-only.efi').read_bytes())
   symbols=json.loads((a.directory/'channel-report.json').read_text())['symbols']
   result=base+0x48000;state=base+0x48010
   u.reg_write(UC_ARM64_REG_X0,base+0x49000)
   u.reg_write(UC_ARM64_REG_X1,result if kind=='channel_poll' else state)
   u.reg_write(UC_ARM64_REG_X2,result)
   seen=[]
   def hook(uc,pc,size,unused):
    if pc==base+0x70000:u.emu_stop();return
    if pc==base+native:
     seen.append(pc);assert u.reg_read(UC_ARM64_REG_X0)==base+0x49000
     u.mem_write(result,struct.pack('<i',-6 if failure else 0))
     if kind=='link_poll':u.mem_write(state,struct.pack('<i',1 if failure else 0))
     ret(ERR(33) if failure else 0)
   u.hook_add(UC_HOOK_CODE,hook)
   u.emu_start(base+symbols['gl_observe_'+kind],base+0x70004,count=2000)
   assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000 and len(seen)==1
   report=struct.unpack('<8Q',u.mem_read(base+symbols['gl_report'],64))
   assert report[0] in (0x50414432474c3032,0x50414432474c3033) and report[1]==phase
   assert report[3]==u.reg_read(UC_ARM64_REG_X0)==(ERR(33) if failure else 0)
   assert report[4]==((1<<64)-6 if failure else 0)
   assert report[5]==int(kind=='link_poll') and report[6]==int(kind=='channel_poll')
   assert u.reg_read(UC_ARM64_REG_SP)==base+0x7f000
   results.append({'part':'native-status-observer','base':hex(base),'kind':kind,'failure':failure})
print(json.dumps({'status':'PASS','scope':'actual ARM code, modeled dependencies; not hardware qualification','cases':results},indent=2))

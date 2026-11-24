#!/usr/bin/env python3
"""Actual original/patched SCM public wrapper equivalence and passive observation.
Boot services, timer, passive CPU/GIC reads and SMC responses are modeled.
One real ARM framebuffer run; remaining render calls model ABI-clobber stress.
No hardware accessed.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('directory',type=Path);p.add_argument('original',type=Path);a=p.parse_args();m=json.loads((a.directory/'manifest.json').read_text());original=a.original.read_bytes();patched=(a.directory/'ScmDxeCompat.stop-observer.efi').read_bytes();assert hashlib.sha256(original).hexdigest()==m['inputSHA256'];assert hashlib.sha256(patched).hexdigest()==m['outputSHA256'];rows=[]
for base in (0x40000000,0x140000000):
 for mode in ('unarmed','success','service-error','unsupported','interrupt-once','interrupt-17','no-smc-return','auth-baseline'):
  snapshots=[]
  for observed,blob in [(False,original),(True,patched)]:
   u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,blob);u.mem_map(base+0x200000,0x800000);u.mem_write(base+0x200000,b'\xa5'*0x800000)
   pe=struct.unpack_from('<I',blob,60)[0];off,n=struct.unpack_from('<II',blob,pe+24+112+5*8);end=off+n
   while off<end:
    page,sz=struct.unpack_from('<II',blob,off)
    for at in range(off+8,off+sz,2):
     ent=struct.unpack_from('<H',blob,at)[0]
     if ent>>12:
      assert ent>>12==10;pos=page+(ent&4095);u.mem_write(base+pos,struct.pack('<Q',struct.unpack_from('<Q',blob,pos)[0]+base))
    off+=sz
   def reg(i):return u.reg_read(UC_ARM64_REG_X0+i)
   def q(o,v):u.mem_write(base+o,struct.pack('<Q',v))
   def ret(v=0):u.reg_write(UC_ARM64_REG_X0,v);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
   q(0xb5a0,base+0x52000);q(0x52018,base+0x60000);q(0x52020,base+0x60004);q(0x50000,1);calls=[];tpl=[];preauth=False
   smc=base+(m['symbols']['scm_stop_observer_smc_instruction'] if observed else 0x6fcc)
   def hook(uc,pc,size,data):
    if observed and pc==base+m['symbols']['scm_stop_observer_context']:ret(0x000103ff80014040)
    elif observed and pc==base+m['symbols']['paint'] and not (base==0x40000000 and mode=='success'):
     # Graphics store/cache effects tested under ASan and one real ARM run;
     # stress ABI preservation around a modeled volatile-register-clobbering paint.
     lr=u.reg_read(UC_ARM64_REG_LR)
     for i in range(19):u.reg_write(UC_ARM64_REG_X0+i,0xabcdef0000000000+i)
     u.reg_write(UC_ARM64_REG_NZCV,0x50000000);u.reg_write(UC_ARM64_REG_PC,lr)
    elif pc==base+0x60000:tpl.append(reg(0));ret(8)
    elif pc==base+0x60004:assert reg(0)==8;ret()
    elif pc in (base+0x5808,base+0x5adc,base+0x1674):ret()
    elif pc==smc:
     calls.append(tuple(reg(i) for i in range(29))+ (u.reg_read(UC_ARM64_REG_X29),u.reg_read(UC_ARM64_REG_X30),u.reg_read(UC_ARM64_REG_SP),u.reg_read(UC_ARM64_REG_NZCV))+tuple(u.reg_read(UC_ARM64_REG_Q0+i) for i in range(32)))
     if len(calls)==1:assert [reg(i) for i in range(6)]==[0x42000205 if preauth else 0x42000206,1,1,0,0,0]
     if mode=='no-smc-return':u.emu_stop();return
     interrupts=1 if mode=='interrupt-once' else 17 if mode=='interrupt-17' else 0
     u.reg_write(UC_ARM64_REG_X0,1 if len(calls)<=interrupts else (1<<64)-1 if mode=='unsupported' else 0)
     for i,v in enumerate([5 if mode=='service-error' else 0,0,0,0,0,0xabc+len(calls)],1):u.reg_write(UC_ARM64_REG_X0+i,v)
     u.reg_write(UC_ARM64_REG_PC,pc+4)
   u.hook_add(UC_HOOK_CODE,hook)
   def run(pc,args):
    for i,v in enumerate(args):u.reg_write(UC_ARM64_REG_X0+i,v)
    u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x70000);u.emu_start(base+pc,base+0x70000,count=100000000)
    assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000;return reg(0)
   fb=base+0x201000;fbbytes=1296*768*4
   if mode=='auth-baseline':
    preauth=True;assert run(0x2410,[base+0xb100,0x02000205,1,base+0x50000,base+0x51000])==0;calls.clear();preauth=False
   if observed and mode!='unarmed':assert run(m['symbols']['scm_stop_observer_arm'],[fb,fbbytes,1296,768,0,0])==0
   # Reset all caller registers/SIMD so native and observed runs have identical input state.
   for i in range(29):u.reg_write(UC_ARM64_REG_X0+i,0x1234000000000000+i)
   u.reg_write(UC_ARM64_REG_X29,0x11223344);u.reg_write(UC_ARM64_REG_NZCV,0xa0000000)
   for i in range(32):u.reg_write(UC_ARM64_REG_Q0+i,(i+1)*0x102030405060708090a0b0c0d0e0f)
   for i,v in enumerate([base+0xb100,0x02000206,1,base+0x50000,base+0x51000]):u.reg_write(UC_ARM64_REG_X0+i,v)
   u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x70000);u.emu_start(base+0x2410,base+0x70000,count=200000000)
   if mode=='no-smc-return':assert u.reg_read(UC_ARM64_REG_PC)==smc
   else:assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000
   status=reg(0);result=bytes(u.mem_read(base+0x51000,32));snapshots.append((calls,status,result))
   if observed:
    assert run(m['symbols']['scm_stop_observer_snapshot'],[base+0x53000])==0;d=list(struct.unpack('<21Q',u.mem_read(base+0x53000,168)))
    if mode=='unarmed':assert not any(d)
    else:
     assert d[0]==0x5041443253434d32 and d[1:4]==[1,1,len(calls)]
     assert d[4]==len(calls)-int(mode=='no-smc-return') and d[6:9]==[0x42000206,1,1] and d[9]==(1 if mode=='no-smc-return' else 2)
     assert run(m['symbols']['scm_stop_observer_disarm'],[])==0
    if mode=='auth-baseline':assert d[11]==0x000103ff80014040 and d[20]==1
    if mode not in ('unarmed',):assert d[12]==d[13]==0x000103ff80014040
    if mode in ('interrupt-once','interrupt-17'):assert d[16]==d[18]==0xabd and d[17]==d[19]==calls[0][7]
    assert bytes(u.mem_read(base+0x200000,4096))==b'\xa5'*4096
    assert bytes(u.mem_read(fb+fbbytes,4096))==b'\xa5'*4096
   if mode!='no-smc-return':assert tpl==([8,8] if mode=='auth-baseline' else [8])
  assert snapshots[0]==snapshots[1],(hex(base),mode,'SMC register/SIMD/stack/flags or public return changed')
  rows.append({'base':hex(base),'case':mode,'SMCEntries':len(snapshots[0][0]),'allSMCRegistersSIMDStackFlagsEqual':True,'publicResultEqual':True,'observer':d})
print(json.dumps({'status':'PASS','scope':__doc__,'imageSHA256':m['outputSHA256'],'cases':rows},indent=2))

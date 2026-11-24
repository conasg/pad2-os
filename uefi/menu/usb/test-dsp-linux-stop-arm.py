"""Execute retained Android q6v5 stop function; sysmon/SMEM/completion modeled.
Confirms request-set -> wait -> request-clear, and timeout behavior, not hardware.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('module',type=Path);a=p.parse_args();b=a.module.read_bytes();assert hashlib.sha256(b).hexdigest()=='80d8ed50bf580181e0886a774350805ab2047a1a864a6fda4fb4f0955e33f4a7'
shoff=struct.unpack_from('<Q',b,40)[0];num=struct.unpack_from('<H',b,60)[0];si=struct.unpack_from('<H',b,62)[0];ss=[struct.unpack_from('<IIQQQQIIQQ',b,shoff+i*64) for i in range(num)];t=ss[si];names=b[t[4]:t[4]+t[5]]
s=next(s for s in ss if names[s[0]:].split(b'\0',1)[0]==b'.text');code=b[s[4]:s[4]+s[5]];rows=[]
for base in (0x40000000,0x140000000):
 for mode in ('normal-ack','timeout','sysmon-acked','already-stopped'):
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,code)
  ctx=base+0x50000;rproc=base+0x51000;state=base+0x52000;sysmon=base+0x53000
  u.mem_write(ctx+8,struct.pack('<Q',rproc));u.mem_write(rproc+0x3cc,struct.pack('<I',0 if mode=='already-stopped' else 2));u.mem_write(ctx+0x18,struct.pack('<Q',state));u.mem_write(ctx+0x20,struct.pack('<I',0));events=[]
  def callret(pc,v=0):u.reg_write(UC_ARM64_REG_X0,v);u.reg_write(UC_ARM64_REG_LR,pc+4);u.reg_write(UC_ARM64_REG_PC,pc+4)
  def hook(uc,pc,n,data):
   if pc==base+0x630:
    assert u.reg_read(UC_ARM64_REG_X0)==sysmon;events.append('sysmon acknowledgement query');callret(pc,mode=='sysmon-acked')
   elif pc in (base+0x654,base+0x678):
    assert u.reg_read(UC_ARM64_REG_X0)==state and u.reg_read(UC_ARM64_REG_X1)==1
    value=u.reg_read(UC_ARM64_REG_X2);assert value==(1 if pc==base+0x654 else 0);events.append('set stop bit0' if value else 'clear stop bit0');callret(pc)
   elif pc==base+0x660:
    assert u.reg_read(UC_ARM64_REG_X0)==ctx+0xa0 and u.reg_read(UC_ARM64_REG_X1)==1250;events.append('wait stop acknowledgement');callret(pc,0 if mode=='timeout' else 1)
  u.hook_add(UC_HOOK_CODE,hook);u.reg_write(UC_ARM64_REG_X0,ctx);u.reg_write(UC_ARM64_REG_X1,sysmon);u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0xf0000)
  u.emu_start(base+0x5fc,base+0xf0000,count=2000);assert u.reg_read(UC_ARM64_REG_PC)==base+0xf0000
  result=u.reg_read(UC_ARM64_REG_X0)&0xffffffff;assert result==(0xffffff92 if mode=='timeout' else 0)
  expected=[] if mode=='already-stopped' else ['sysmon acknowledgement query'] if mode=='sysmon-acked' else ['sysmon acknowledgement query','set stop bit0','wait stop acknowledgement','clear stop bit0'];assert events==expected
  rows.append({'base':hex(base),'case':mode,'events':events,'result':hex(result)})
print(json.dumps({'status':'PASS','scope':__doc__,'cases':rows},indent=2))

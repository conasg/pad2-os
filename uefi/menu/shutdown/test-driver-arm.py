#!/usr/bin/env python3
"""Execute the actual patched ARM64 notification and RX gate under Unicorn.
Transport callbacks are modeled, not real PMIC firmware qualification.
"""
import argparse,json,struct,hashlib
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('directory',type=Path);a=p.parse_args()
# Anchor modeled callback identities to the actual pinned driver, not only constants.
glink_path=Path(__file__).resolve().parents[3]/'build/uefi-power-usb-20261113/channel-drivers-r8/GLinkDxe.shutdown-only.efi'
glink_image=glink_path.read_bytes()
assert hashlib.sha256(glink_image).hexdigest()=='a0805c186142a3a1e37c3a030a6d8aa59ee0ff5dbe4bc9893ca8aca24b49fac3'
assert struct.unpack_from('<Q',glink_image,0xd0c8+5*8)[0]==0x1644
assert struct.unpack_from('<Q',glink_image,0xd0c8+16*8)[0]==0xf5d8
image=(a.directory/'PmicGlinkDxe.shutdown-test.efi').read_bytes()
symbols=json.loads((a.directory/'manifest.json').read_text())['symbols']
def run(base,case):
 u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x40000);u.mem_write(base,image)
 # Driver linked at imagebase zero: every local/external RVA must relocate.
 transport=base+0x20000;bs=base+0x21000;channel=base+0x22000
 tx=base+0x30000;poll=tx+4;wait=tx+8;finish=tx+12;end=tx+16
 credit=case.startswith('credit-') or case.startswith('unsafe-')
 if credit:
  glink=base+0x10000;transport=glink+0xd0c8;tx=glink+0x1644;poll=glink+(0x1874 if case=='unsafe-original-poll' else 0xf5dc if case=='unsafe-foreign-poll' else 0xf5d8)
 u.mem_write(tx,b'\xc0\x03\x5f\xd6'*5)
 for stub in (tx,poll,wait,finish,end):u.mem_write(stub,b'\xc0\x03\x5f\xd6')
 def q(at,v):u.mem_write(at,struct.pack('<Q',v))
 q(base+0xb260,transport);q(base+0xb268,channel);q(base+0xb6e8,bs)
 q(transport+5*8,tx);q(transport+16*8,poll);q(bs+31*8,wait)
 if credit:
  q(transport,0x10001);q(channel+104,base+0x26000);q(base+0x26000+160,base+0x27000)
  q(base+0x26000+96,glink+(0x5888 if case.startswith('unsafe-') else 0x5884));q(base+0x27000+136,glink+0x3974)
 u.mem_write(base+0xb270,bytes([1,0 if case=='notready' else 1,1,1]))
 u.reg_write(UC_ARM64_REG_SP,base+0x3f000);u.reg_write(UC_ARM64_REG_LR,end)
 stats={'send':0,'poll':0,'wait':0,'accepted':0};saved=[]
 def ret(value=0):u.reg_write(UC_ARM64_REG_X0,value);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
 def hook(uc,pc,size,unused):
  if pc==end:uc.emu_stop();return
  if pc==tx:
   stats['send']+=1
   assert u.reg_read(UC_ARM64_REG_X0)==channel
   assert u.reg_read(UC_ARM64_REG_X1)==0x47
   ptr=u.reg_read(UC_ARM64_REG_X2);n=u.reg_read(UC_ARM64_REG_X3)
   assert bytes(u.mem_read(ptr,n))==struct.pack('<III',0x800a,1,0x47)
   assert u.mem_read(base+0xb272,1)==b'\0' # stale TX completion cleared
   if credit:
    refuses=99 if case=='credit-last' else 100 if case in ('credit-never','credit-poll-error','credit-stale-ack','unsafe-no-intent','unsafe-original-poll','unsafe-foreign-poll') else 1
    if stats['send']<=refuses:
     u.mem_write(u.reg_read(UC_ARM64_REG_X5),struct.pack('<i',-5));ret(0 if case=='credit-native-inconsistent' else (1<<63)|33);return
    stats['accepted']+=1
   u.mem_write(u.reg_read(UC_ARM64_REG_X5),struct.pack('<i',-11 if case=='send-native-error' else 0))
   ret((1<<63)|7 if case=='senderror' else (1<<63)|21 if case=='send-compromised' else 0)
  elif pc==poll:
   stats['poll']+=1
   u.mem_write(u.reg_read(UC_ARM64_REG_X1),struct.pack('<i',-11 if case=='poll-native-error' else 0))
   if credit and not stats['accepted']:
    if case=='credit-poll-error':ret((1<<63)|33);return
    if case!='credit-stale-ack':ret();return
   if case=='credit-error-after-accept' and stats['accepted']:ret((1<<63)|33);return
   if case in ('pollerror','poll-compromised','poll-native-error'):
    ret((1<<63)|7 if case=='pollerror' else (1<<63)|21 if case=='poll-compromised' else 0);return
   if case=='linkdrop':u.mem_write(base+0xb271,b'\0');ret();return
   if case not in ('notxdone','credit-stale-ack'):u.mem_write(base+0xb272,b'\1')
   if case=='timeout':ret();return
   msg=[0x800a,1,0x47]
   if case=='unrelated':msg[2]=0x30
   if case=='owner':msg[0]=0x800b
   if case=='type':msg[1]=2
   if case=='reject':msg.append(1)
   if case=='statuszero':msg.append(0)
   if case=='oversize':msg.extend([0,0])
   data=struct.pack('<'+'I'*len(msg),*msg)
   if case=='short':data=data[:8]
   ptr=base+0x23000;u.mem_write(ptr,data)
   saved.append(u.reg_read(UC_ARM64_REG_LR));u.reg_write(UC_ARM64_REG_LR,finish)
   for reg in (UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X5):u.reg_write(reg,0)
   u.reg_write(UC_ARM64_REG_X3,ptr);u.reg_write(UC_ARM64_REG_X4,len(data))
   u.reg_write(UC_ARM64_REG_PC,base+0x26b0)
  elif pc==finish:
   u.reg_write(UC_ARM64_REG_X0,0);u.reg_write(UC_ARM64_REG_PC,saved.pop())
  elif pc==base+0x26b4:
   # Real first instruction/trampoline executed. Model original RX remainder.
   u.reg_write(UC_ARM64_REG_SP,u.reg_read(UC_ARM64_REG_SP)+0x50);ret()
  elif pc==base+0x2080:ret() # release short RX; do not run unsafe old parser
  elif pc==wait:stats['wait']+=1;assert u.reg_read(UC_ARM64_REG_X0)==10000;ret()
 u.hook_add(UC_HOOK_CODE,hook)
 # Exercise the actual public protocol slot19 wrapper and the patched target.
 assert struct.unpack_from('<Q',image,0xb0b8+19*8)[0]==0x1ce0
 u.emu_start(base+0x1ce0,end+4,count=200000)
 assert u.reg_read(UC_ARM64_REG_PC)==end,'did not return within instruction budget'
 status=u.reg_read(UC_ARM64_REG_X0)
 assert (status==0)==(case in ('success','statuszero','credit-once','credit-last')),(case,hex(status))
 assert stats['send']<=100 and stats['poll']<=199 and stats['wait']<=199
 if not credit:assert stats['send']<=1
 if case=='credit-once':assert stats['send']==2 and stats['accepted']==1 and stats['poll']==2
 if case=='credit-last':assert stats['send']==100 and stats['accepted']==1 and stats['poll']==100
 if case=='credit-never':assert stats['send']==100 and stats['accepted']==0 and stats['poll']==99 and status==(1<<63)|18
 if case in ('credit-native-inconsistent','unsafe-no-intent','unsafe-original-poll','unsafe-foreign-poll'):assert stats['send']==1 and not stats['poll']
 if case=='credit-error-after-accept':assert stats['send']==2 and stats['accepted']==1 and stats['poll']==2
 assert u.reg_read(UC_ARM64_REG_SP)==base+0x3f000,'stack imbalance'
 assert u.mem_read(base+symbols['state'],4)==bytes(4),'pending flag leaked'
 if 'shutdown_diagnostics' in symbols:
  buf=base+0x24000
  u.mem_write(buf-8,struct.pack('<Q',0x1122334455667788))
  u.mem_write(buf+160,struct.pack('<Q',0x8877665544332211))
  u.reg_write(UC_ARM64_REG_X0,buf);u.reg_write(UC_ARM64_REG_LR,end)
  u.emu_start(base+symbols['shutdown_diagnostics'],end+4,count=2000)
  assert u.reg_read(UC_ARM64_REG_PC)==end and u.reg_read(UC_ARM64_REG_X0)==0
  d=struct.unpack('<20Q',u.mem_read(buf,160))
  assert d[0]==0x5041443253443031 and d[1]==6 and d[6]==stats['poll'] and d[17]==status
  if not credit:
   assert d[2]==((1<<63)|7 if case=='senderror' else (1<<63)|21 if case=='send-compromised' else 0)
   assert d[3]==((1<<64)-11 if case=='send-native-error' else 0)
   assert d[4]==((1<<63)|7 if case=='pollerror' else (1<<63)|21 if case=='poll-compromised' else 0)
  assert d[5]==((1<<64)-11 if case=='poll-native-error' else 0)
  assert u.mem_read(buf-8,8)==struct.pack('<Q',0x1122334455667788)
  assert u.mem_read(buf+160,8)==struct.pack('<Q',0x8877665544332211)
  u.reg_write(UC_ARM64_REG_X0,0);u.reg_write(UC_ARM64_REG_LR,end)
  u.emu_start(base+symbols['shutdown_diagnostics'],end+4,count=2000)
  assert u.reg_read(UC_ARM64_REG_X0)==(1<<63)|2
 if 'shutdown_submit_diagnostics' in symbols:
  buf=base+0x24000;u.mem_write(buf-8,struct.pack('<Q',0x1234));u.mem_write(buf+64,struct.pack('<Q',0x5678))
  u.reg_write(UC_ARM64_REG_X0,buf);u.reg_write(UC_ARM64_REG_LR,end);u.emu_start(base+symbols['shutdown_submit_diagnostics'],end+4,count=2000)
  report=struct.unpack('<8Q',u.mem_read(buf,64));assert report[0]==0x5041443253533031 and report[1]==stats['send']
  assert u.mem_read(buf-8,8)==struct.pack('<Q',0x1234) and u.mem_read(buf+64,8)==struct.pack('<Q',0x5678)
  if credit:assert report[4]==stats['accepted'] and report[2]<=report[1] and report[3]<=99
 return {'base':hex(base),'case':case,'status':hex(status),**stats}
cases=['success','statuszero','notready','senderror','pollerror','timeout','linkdrop','unrelated','owner','type','reject','oversize','short','notxdone','send-compromised','poll-compromised','send-native-error','poll-native-error']
cases+=['credit-once','credit-last','credit-never','credit-poll-error','credit-stale-ack','credit-native-inconsistent','unsafe-no-intent','unsafe-original-poll','unsafe-foreign-poll','credit-error-after-accept']
results=[run(base,c) for base in (0x40000000,0x80000000,0x140000000) for c in cases]
print(json.dumps({'status':'PASS','scope':'actual ARM code; modeled transport; not hardware','cases':results},indent=2))

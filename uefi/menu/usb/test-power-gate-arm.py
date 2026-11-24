#!/usr/bin/env python3
"""Execute appended USB gate and native RX release at relocated image bases.
Transport/Boot Services are modeled. No hardware power or full handoff proof.
"""
import argparse,json,struct,hashlib
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('directory',type=Path);a=p.parse_args();report=json.loads((a.directory/'manifest.json').read_text());blob=(a.directory/'PmicGlinkDxe.usb-power.efi').read_bytes();assert hashlib.sha256(blob).hexdigest()==report['outputSHA256'];rows=[]
ERR=1<<63
for base in (0x40000000,0x140000000):
 for mode in ('ok','send-error','poll-error','timeout','no-tx-done','wrong-property','remote-error','short','foreign-first','free-error','conflicting-duplicate','unauthorized','higher-tpl','null-rx','ap-on','ap-off','boost-on','boost-off','subscribe-12','subscribe-16','subscribe-bad-size','subscribe-source','emergency-off','close-success','close-timeout','close-native-error','close-poll-error','close-not-ready','credit-late','credit-timeout','credit-badroute','credit-poll-error','credit-earlytx','credit-earlyreply','credit-linkloss'):
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,blob)
  # Apply all original DIR64 fixups as an actual PE loader would.
  pe=struct.unpack_from('<I',blob,60)[0];opt=pe+24;rel_rva,rel_size=struct.unpack_from('<II',blob,opt+112+5*8);off=rel_rva
  while off<rel_rva+rel_size:
   page,n=struct.unpack_from('<II',blob,off);assert n>=8
   for i in range(off+8,off+n,2):
    ent=struct.unpack_from('<H',blob,i)[0];kind=ent>>12
    if kind:assert kind==10;at=page+(ent&4095);u.mem_write(base+at,struct.pack('<Q',struct.unpack_from('<Q',blob,at)[0]+base))
   off+=n
  def q(at,v):u.mem_write(base+at,struct.pack('<Q',v))
  def v(r):return u.reg_read(r)
  def ret(value=0):u.reg_write(UC_ARM64_REG_X0,value);u.reg_write(UC_ARM64_REG_PC,v(UC_ARM64_REG_LR))
  for at,val in [(0xb260,base+0x50000),(0xb268,0x1234),(0xb6e8,base+0x51000),(0x50020,base+0x6001c),(0x50028,base+0x60000),(0x50080,base+0x60004),(0x50040,base+0x60008),(0x51018,base+0x6000c),(0x51020,base+0x60010),(0x510f8,base+0x60014)]:q(at,val)
  u.mem_write(base+0xb270,b'\1\1\0');
  if mode=='close-not-ready':u.mem_write(base+0xb271,b'\0')
  u.mem_write(base+0x52000,b'\x34\x12\0\0')
  credit=mode.startswith('credit-');transport_channel=base+0x85000 if credit else 0x1234
  if credit:
   q(0xb260,base+0x8d0c8);q(0xb268,transport_channel)
   for at,val in [(0x8d0c8,0x10001),(0x8d0c8+40,base+0x81644),(0x8d0c8+128,base+0x8f5d8),(0x8d0c8+64,base+0x60008),(0x85000+104,base+0x86000),(0x86000+96,base+0x85884),(0x86000+160,base+0x87000),(0x87000+136,base+(0x83978 if mode=='credit-badroute' else 0x83974))]:q(at,val)
  accepted=False
  sends=0;polls=0;waits=0;frees=0;forwards=0;tpl=8 if mode in ('higher-tpl','emergency-off') else 4;levels=[];poll_return=0;packet=[];closes=0;source_polling=False
  def hook(uc,pc,size,data):
   global sends,polls,waits,frees,forwards,tpl,poll_return,packet,closes,accepted
   if pc==base+0x6000c:
    requested=v(UC_ARM64_REG_X0);assert requested>=tpl;old=tpl;tpl=requested;levels.append(tpl);ret(old)
   elif pc==base+0x60010:
    requested=v(UC_ARM64_REG_X0);assert requested<=tpl;tpl=requested;levels.append(tpl);ret()
   elif pc==base+0x60014:assert v(UC_ARM64_REG_X0)==10000;waits+=1;ret()
   elif pc in (base+0x60000,base+0x81644):
    assert tpl==16;sends+=1;n=v(UC_ARM64_REG_X3);assert n==(28 if mode.startswith('subscribe') else 24)
    packet=list(struct.unpack('<'+str(n//4)+'I',u.mem_read(v(UC_ARM64_REG_X2),n)));assert packet==expected
    assert v(UC_ARM64_REG_X0)==transport_channel and v(UC_ARM64_REG_X1)==packet[2]
    if credit and (mode!='credit-late' or sends<=2):
     u.mem_write(v(UC_ARM64_REG_X5),struct.pack('<i',-5))
     if mode=='credit-earlytx':u.mem_write(base+0xb272,b'\1')
     ret(ERR|33);return
    accepted=True
    u.mem_write(v(UC_ARM64_REG_X5),struct.pack('<i',0));ret(ERR|7 if mode=='send-error' else 0)
   elif pc==base+0x6001c:
    closes+=1;assert v(UC_ARM64_REG_X0)==0x1234;u.mem_write(v(UC_ARM64_REG_X1),struct.pack('<i',0));ret(ERR|7 if mode=='close-native-error' else 0)
   elif pc in (base+0x60004,base+0x8f5d8):
    polls+=1;assert polls<=100;u.mem_write(v(UC_ARM64_REG_X1),struct.pack('<i',0))
    if credit and not accepted and mode!='credit-earlyreply':
     if mode=='credit-linkloss':u.mem_write(base+0xb271,b'\0')
     ret(ERR|7 if mode=='credit-poll-error' else 0);return
    if mode.startswith('close-'):
     if mode=='close-success':u.mem_write(base+0xb271,b'\0')
     ret(ERR|7 if mode=='close-poll-error' else 0);return
    if mode in ('poll-error','timeout'):ret(ERR|7 if mode=='poll-error' else 0);return
    reply=[0x800a,1,packet[2],packet[4],5000000,0];n=24
    if mode.startswith('subscribe'):
     reply=[0x800a,1,4,0,0,0];n=16 if mode=='subscribe-16' else 12
     if mode=='subscribe-bad-size':n=28
     if mode=='subscribe-source' and polls==1:reply=[0x800a,2,7,0x50,0,0];n=16
     if source_polling:reply=[0x800a,2,7,0x51,0,0];n=16
    if mode=='wrong-property':reply[3]+=1
    if mode=='remote-error':reply[5]=1
    if mode=='foreign-first' and polls==1:reply[2]=0x123
    if mode=='short':n=8
    if mode=='conflicting-duplicate' and polls>1:reply[4]+=1
    u.mem_write(base+0x53000,struct.pack('<6I',*reply))
    u.mem_write(base+0xb272,bytes([int(mode not in ('no-tx-done','credit-earlyreply') and not(mode=='conflicting-duplicate' and polls==1))]))
    poll_return=v(UC_ARM64_REG_LR);u.reg_write(UC_ARM64_REG_LR,base+0x60018)
    for r,x in zip((UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4,UC_ARM64_REG_X5),(0,0,0,0 if mode=='null-rx' else base+0x53000,n,0)):u.reg_write(r,x)
    u.reg_write(UC_ARM64_REG_PC,base+0x26b0)
   elif pc==base+0x60018:u.reg_write(UC_ARM64_REG_PC,poll_return);u.reg_write(UC_ARM64_REG_X0,0)
   elif pc==base+0x60008:
    assert v(UC_ARM64_REG_X0)==transport_channel and v(UC_ARM64_REG_X1)==base+0x53000 and v(UC_ARM64_REG_X2)==1
    frees+=1;u.mem_write(v(UC_ARM64_REG_X3),struct.pack('<i',0));ret(ERR|7 if mode=='free-error' else 0)
   elif pc==base+report['symbols']['previous_rx']:forwards+=1;ret()
  u.hook_add(UC_HOOK_CODE,hook)
  control=mode in ('ap-on','ap-off','boost-on','boost-off','emergency-off');is_ap=mode.startswith('ap-');is_set=control or mode=='unauthorized';on=int(mode.endswith('-on') or mode=='unauthorized')
  expected=[0x800a,1,0x33 if is_set else 0x32,0,17 if is_ap else 24 if is_set else 1,on]
  args=[1,3 if is_ap else 4 if is_set else 1,int(is_set),on,base+0x52000,int(control)]
  if mode.startswith('subscribe'):expected=[0x800a,2,4,0,0,0,0];args=[1,5,0,0,base+0x52000,0]
  for r,x in zip((UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4,UC_ARM64_REG_X5),args):u.reg_write(r,x)
  u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x70000)
  u.emu_start(base+report['symbols']['usb_power_close' if mode.startswith('close-') else 'usb_power_request'],base+0x70000,count=200000)
  assert v(UC_ARM64_REG_PC)==base+0x70000
  result=v(UC_ARM64_REG_X0);assert (result==0)==(mode in ('ok','foreign-first','ap-on','ap-off','boost-on','boost-off','emergency-off','credit-late') or mode.startswith('subscribe') and mode!='subscribe-bad-size' or mode=='close-success'),(mode,hex(result))
  assert tpl==(8 if mode in ('higher-tpl','emergency-off') else 4)
  if credit:
   if mode=='credit-late':assert sends==3 and polls==3 and frees==1
   elif mode=='credit-timeout':assert sends==100 and polls==99 and frees==0
   else:assert sends==1 and polls==int(mode in ('credit-poll-error','credit-earlyreply','credit-linkloss')) and frees==int(mode=='credit-earlyreply')
  elif mode.startswith('close-'):assert sends==frees==forwards==0 and closes==(mode!='close-not-ready')
  elif mode in ('unauthorized','higher-tpl'):assert sends==polls==frees==0
  elif mode=='null-rx':assert frees==0
  elif mode=='foreign-first':assert frees==1 and forwards==1
  else:assert forwards==0 and frees== (polls if mode not in ('poll-error','timeout') else 0)
  value=struct.unpack('<I',u.mem_read(base+0x52000,4))[0];assert value==(0x1234 if result or mode.startswith('close-') else 0 if mode.startswith('subscribe') else 5000000)
  if mode=='subscribe-source':
   source_polling=True;u.reg_write(UC_ARM64_REG_X0,base+0x52008);u.reg_write(UC_ARM64_REG_X1,base+0x5200c)
   u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x70000)
   u.emu_start(base+report['symbols']['usb_power_source'],base+0x70000,count=20000)
   assert v(UC_ARM64_REG_PC)==base+0x70000 and v(UC_ARM64_REG_X0)==0
   assert struct.unpack('<2I',u.mem_read(base+0x52008,8))==(1,0)
  q(0x53ff8,0x1122334455667788);q(0x540a0,0x8877665544332211)
  u.reg_write(UC_ARM64_REG_X0,base+0x54000);u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x70000)
  u.emu_start(base+report['symbols']['usb_power_diagnostics'],base+0x70000,count=10000)
  assert v(UC_ARM64_REG_PC)==base+0x70000 and v(UC_ARM64_REG_X0)==0
  assert struct.unpack('<Q',u.mem_read(base+0x54000,8))[0]==0x5041443255503033
  assert struct.unpack('<Q',u.mem_read(base+0x53ff8,8))[0]==0x1122334455667788 and struct.unpack('<Q',u.mem_read(base+0x540a0,8))[0]==0x8877665544332211
  diag=struct.unpack('<20Q',u.mem_read(base+0x54000,160))
  if mode=='subscribe-bad-size':assert diag[12]==28 and diag[13:19]==(0x800a,1,4,0,0,0) and diag[19]==1
  if mode=='null-rx':assert diag[12]==24 and diag[13:19]==(0,)*6 and diag[19]==3
  if mode=='short':assert diag[12]==8 and diag[13:15]==(0x800a,1) and diag[15:19]==(0,)*4 and diag[19]==3
  if mode in ('ok','free-error'):assert diag[12]==24 and diag[13:19]==(0x800a,1,0x32,1,5000000,0) and diag[19]==(4 if mode=='free-error' else 1)
  if 'usb_power_submit_diagnostics' in report['symbols']:
   q(0x54ff8,0x1122334455667788);q(0x55040,0x8877665544332211)
   u.reg_write(UC_ARM64_REG_X0,base+0x55000);u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0x70000)
   u.emu_start(base+report['symbols']['usb_power_submit_diagnostics'],base+0x70000,count=10000)
   d=struct.unpack('<8Q',u.mem_read(base+0x55000,64));assert d[0]==0x5041443255505331
   assert struct.unpack('<Q',u.mem_read(base+0x54ff8,8))[0]==0x1122334455667788 and struct.unpack('<Q',u.mem_read(base+0x55040,8))[0]==0x8877665544332211
   if credit:
    assert d[1]==sends and d[4]==int(accepted)
    if mode=='credit-late':assert d[2:4]==(2,2) and d[5]==0
    if mode=='credit-timeout':assert d[2:4]==(100,99) and d[5]==ERR|18
  rows.append({'base':hex(base),'case':mode,'result':hex(result),'sends':sends,'polls':polls,'frees':frees,'forwards':forwards,'tpl':levels})
print(json.dumps({'status':'PASS','scope':__doc__,'imageSHA256':report['outputSHA256'],'cases':rows},indent=2))

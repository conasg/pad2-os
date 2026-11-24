#!/usr/bin/env python3
"""Execute the appended gate's emergency boost-off at two relocated image bases.
Session state persists across calls: a boost-on whose reply is lost poisons the
session, then an authorized off at TPL_CALLBACK must still be transmitted and is
confirmed only by low VBUS reads. Transport, RX delivery and Boot Services are
modeled; the gate and the original native RX release run as compiled code.
No hardware power or full handoff proof.
"""
import argparse,json,struct,hashlib
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('directory',type=Path);a=p.parse_args()
report=json.loads((a.directory/'manifest.json').read_text());blob=(a.directory/'PmicGlinkDxe.usb-power.efi').read_bytes()
assert hashlib.sha256(blob).hexdigest()==report['outputSHA256'];sym=report['symbols']
ERR=1<<63;DENIED=ERR|15;DEVICE=ERR|7;TIMEOUT=ERR|18;rows=[]
class Run:
 def __init__(s,base,vbus,lose=(),refuse=(),short_idle=False):
  s.short_idle=short_idle;s.forwards=0;s.frees=0;s.base=base;s.vbus=vbus;s.lose=set(lose);s.refuse=set(refuse);s.sends=[];s.buffers=[];s.tpl=4;s.waits=0;s.pending=[];s.boost=0;s.off_at=None
  u=s.u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,blob)
  pe=struct.unpack_from('<I',blob,60)[0];opt=pe+24;rel_rva,rel_size=struct.unpack_from('<II',blob,opt+112+5*8);off=rel_rva
  while off<rel_rva+rel_size:
   page,n=struct.unpack_from('<II',blob,off)
   for i in range(off+8,off+n,2):
    ent=struct.unpack_from('<H',blob,i)[0]
    if ent>>12:at=page+(ent&4095);u.mem_write(base+at,struct.pack('<Q',struct.unpack_from('<Q',blob,at)[0]+base))
   off+=n
  for at,val in [(0xb260,base+0x50000),(0xb268,0x1234),(0xb6e8,base+0x51000),(0x50020,base+0x6001c),(0x50028,base+0x60000),(0x50080,base+0x60004),(0x50040,base+0x60008),(0x51018,base+0x6000c),(0x51020,base+0x60010),(0x510f8,base+0x60014)]:
   u.mem_write(base+at,struct.pack('<Q',val))
  u.mem_write(base+0xb270,b'\1\1\0');u.hook_add(UC_HOOK_CODE,s.hook)
 def v(s,r):return s.u.reg_read(r)
 def ret(s,x=0):s.u.reg_write(UC_ARM64_REG_X0,x);s.u.reg_write(UC_ARM64_REG_PC,s.v(UC_ARM64_REG_LR))
 def hook(s,uc,pc,size,data):
  b=s.base
  if pc==b+0x6000c:r=s.v(UC_ARM64_REG_X0);assert r>=s.tpl;old=s.tpl;s.tpl=r;s.ret(old)
  elif pc==b+0x60010:r=s.v(UC_ARM64_REG_X0);assert r<=s.tpl;s.tpl=r;s.ret()
  elif pc==b+0x60014:s.waits+=1;s.ret()
  elif pc==b+0x60000:
   assert s.tpl==16;n=s.v(UC_ARM64_REG_X3);assert n==24
   buf=s.v(UC_ARM64_REG_X2);pk=list(struct.unpack('<6I',uc.mem_read(buf,24)))
   assert s.v(UC_ARM64_REG_X1)==pk[2]
   i=len(s.sends);s.sends.append(pk);s.buffers.append(buf)
   if i in s.refuse:uc.mem_write(s.v(UC_ARM64_REG_X5),struct.pack('<i',-11));s.ret(DEVICE);return
   if pk[2]==0x33 and pk[4]==0x18:s.boost=pk[5];s.off_at=None if pk[5] else i
   value=pk[5]
   if pk[2]==0x32 and pk[4]==1:value=5000000 if s.boost else s.vbus(i-(s.off_at or 0))
   if i not in s.lose:s.pending.append([0x800a,1,pk[2],pk[4],value,0])
   uc.mem_write(s.v(UC_ARM64_REG_X5),struct.pack('<i',0));uc.mem_write(b+0xb272,b'\1');s.ret(0)
  elif pc==b+0x60004:
   uc.mem_write(s.v(UC_ARM64_REG_X1),struct.pack('<i',0))
   n=24
   if not s.pending and s.short_idle and len(s.sends)==2:
    s.short_idle=False;s.pending.append(None) # one 8-byte frame while no request is active
   if not s.pending:s.ret(0);return
   item=s.pending.pop(0)
   if item is None:uc.mem_write(b+0x53000,struct.pack('<6I',0x800a,1,0,0,0,0));n=8
   elif isinstance(item,tuple):words,n=item;uc.mem_write(b+0x53000,struct.pack('<6I',*(words+[0]*(6-len(words)))))
   else:uc.mem_write(b+0x53000,struct.pack('<6I',*item))
   s.poll_return=s.v(UC_ARM64_REG_LR);uc.reg_write(UC_ARM64_REG_LR,b+0x60018)
   for r,x in zip((UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4,UC_ARM64_REG_X5),(0,0,0,b+0x53000,n,0)):uc.reg_write(r,x)
   uc.reg_write(UC_ARM64_REG_PC,b+0x26b0)
  elif pc==b+0x60018:uc.reg_write(UC_ARM64_REG_PC,s.poll_return);uc.reg_write(UC_ARM64_REG_X0,0)
  elif pc==b+0x60008:s.frees+=1;uc.mem_write(s.v(UC_ARM64_REG_X3),struct.pack('<i',0));s.ret(0)
  elif pc==b+sym['previous_rx']:s.forwards+=1;s.ret()
  elif pc==b+0x6001c:raise AssertionError('close not expected')
 def call(s,name,args,tpl=4):
  u=s.u;s.tpl=tpl
  for r,x in zip((UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4,UC_ARM64_REG_X5),args):u.reg_write(r,x)
  u.reg_write(UC_ARM64_REG_SP,s.base+0xff000);u.reg_write(UC_ARM64_REG_LR,s.base+0x70000)
  u.emu_start(s.base+sym[name],s.base+0x70000,count=2000000)
  assert s.v(UC_ARM64_REG_PC)==s.base+0x70000 and s.tpl==tpl
  return s.v(UC_ARM64_REG_X0)
 def req(s,prop,set_,value,auth,tpl=4):
  s.u.mem_write(s.base+0x52000,b'\xad\xde\0\0')
  return s.call('usb_power_request',[1,prop,set_,value,s.base+0x52000,auth],tpl)
 def events(s):
  s.call('usb_power_events',[s.base+0x55000]);return struct.unpack('<34Q',s.u.mem_read(s.base+0x55000,272))
 def diag(s):
  s.call('usb_power_diagnostics',[s.base+0x54000]);return struct.unpack('<20Q',s.u.mem_read(s.base+0x54000,160))
def low(i):return 300000
def decay(i):return [4200000,1900000,600000][i-1] if 1<=i<=3 else 250000
for base in (0x40000000,0x140000000):
 # 1. Lost boost-on reply, then authorized off from the child timer (TPL_CALLBACK).
 r=Run(base,low,lose={0})
 assert r.req(4,1,1,1)==TIMEOUT and r.boost==1
 assert r.req(4,1,0,1,tpl=8)==0 and r.boost==0
 assert [x[2] for x in r.sends]==[0x33,0x33,0x32,0x32] and r.sends[1][5]==0
 assert len(set(r.buffers[1:]))==3 and r.buffers[0] not in r.buffers[1:]
 d=r.diag();assert d[5]&0x1a==0x1a and (d[5]>>8)&0xff==1 and (d[5]>>16)&0xff==3 and d[5]>>32==300000
 # Confirmed off is sticky and nothing else is admitted.
 n=len(r.sends)
 assert r.req(4,1,0,1)==0 and r.req(4,1,1,1)==DENIED and r.req(1,0,0,0)==DENIED and r.req(6,1,0,1)==DENIED
 assert len(r.sends)==n
 rows.append({'base':hex(base),'case':'lost-on-then-callback-off','sends':len(r.sends),'waits':r.waits})
 # 2. Slow VBUS decay: needs two consecutive lows after it falls.
 r=Run(base,decay,lose={0})
 assert r.req(4,1,1,1)==TIMEOUT and r.req(4,1,0,1)==0
 assert len(r.sends)==2+4,len(r.sends)
 rows.append({'base':hex(base),'case':'slow-decay','sends':len(r.sends),'waits':r.waits})
 # 3. VBUS stays high (external supply): off sent, never confirmed.
 r=Run(base,lambda i:5100000,lose={0})
 assert r.req(4,1,1,1)==TIMEOUT and r.req(4,1,0,1,tpl=8)==DEVICE
 assert len(r.sends)==2+8 and r.sends[1][2]==0x33 and r.sends[1][5]==0
 assert r.diag()[5]&0x18==0x08
 rows.append({'base':hex(base),'case':'vbus-stays-high','sends':len(r.sends),'waits':r.waits})
 # 4. Unauthorized off after poisoning: refused before transmission.
 r=Run(base,low,lose={0})
 assert r.req(4,1,1,1)==TIMEOUT and r.req(4,1,0,0)==DENIED and len(r.sends)==1
 rows.append({'base':hex(base),'case':'unauthorized-off','sends':len(r.sends)})
 # 5. Lost reply to an ordinary off: resent from a spare buffer and confirmed.
 r=Run(base,low,lose={1})
 assert r.req(4,1,1,1)==0 and r.req(4,1,0,1)==0
 assert [x[2] for x in r.sends]==[0x33,0x33,0x33,0x32,0x32] and r.buffers[0]==r.buffers[1] and r.buffers[2]!=r.buffers[1]
 rows.append({'base':hex(base),'case':'lost-off-resent','sends':len(r.sends)})
 # 6. A lost confirmation read: unconfirmed; the retry needs one more low read.
 r=Run(base,low,lose={0,2})
 assert r.req(4,1,1,1)==TIMEOUT and r.req(4,1,0,1)==DEVICE and len(r.sends)==3
 assert r.req(4,1,0,1)==0 and len(r.sends)==3+1+3
 rows.append({'base':hex(base),'case':'lost-read-retry','sends':len(r.sends)})
 # 7. Ordinary path untouched: on/off with replies, no emergency state.
 r=Run(base,low)
 assert r.req(4,1,1,1)==0 and r.req(4,1,0,1,tpl=8)==0 and len(r.sends)==2 and r.diag()[5]==0
 rows.append({'base':hex(base),'case':'ordinary-on-off','sends':len(r.sends)})
 # 8. The transport refuses the off itself: no reads, never confirmed.
 r=Run(base,low,lose={0},refuse={1})
 assert r.req(4,1,1,1)==TIMEOUT and r.req(4,1,0,1)==DEVICE and len(r.sends)==2 and r.boost==1
 assert r.diag()[5]&0x18==0x08
 rows.append({'base':hex(base),'case':'off-refused','sends':len(r.sends)})
 # 9. REVIEW-6: an 8-byte frame during the idle drain is consumed by the gate (never the
 #    native parser); the fault it latches fails the read, so nothing confirms this attempt.
 r=Run(base,low,lose={0},short_idle=True)
 assert r.req(4,1,1,1)==TIMEOUT and r.req(4,1,0,1)==DEVICE and r.forwards==0 and r.short_idle is False
 assert r.diag()[19]==3 and r.diag()[12]==8
 f=r.frees;assert r.req(4,1,0,1)==0 and r.forwards==0
 if 'usb_power_events' in sym:
  e=r.events();assert e[0]==0x5041443255504556 and e[1]==1 and e[2]==(3<<56)|(8<<48),[hex(x) for x in e[:3]]
 rows.append({'base':hex(base),'case':'short-frame-in-drain','sends':len(r.sends),'frees':r.frees})
 if 'usb_power_events' in sym:
  # 10. r6 event ring: an unobserved notification is recorded, then forwarded unchanged;
  #     replies (type 1) are not recorded; the request is unaffected.
  r=Run(base,low);r.pending.append(([0x800a,2,7,0x55],16))
  assert r.req(4,1,1,1)==0 and r.forwards==1 and len(r.sends)==1
  e=r.events();assert e[1]==1 and e[2]==(2<<56)|(16<<48)|(7<<32)|0x55 and not any(e[3:]),[hex(x) for x in e[:4]]
  rows.append({'base':hex(base),'case':'event-ring-notification','forwards':r.forwards})
print(json.dumps({'status':'PASS','scope':__doc__,'imageSHA256':report['outputSHA256'],'cases':rows},indent=2))

"""Actual native Smp2p item selection and GLink -> IPCC send instructions.
MMIO backing is modeled. Native 2B88 initializes the original protocol tables;
no preseeded runtime route, IPC handle initialization, or IRQ registration.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE,UC_HOOK_MEM_WRITE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('drivers',type=Path);a=p.parse_args();rows=[]
paths={'smp':('Smp2pDxe/Smp2pDxe.efi','640ff00e68920d1447564d42267a203b9aea0dab2fbcb52e2db9670264ef8e70'),'ipc':('IPCCDxe/IPCCDxe.efi','9a022d49174c555b3a298fbcbd1783df87154226cbc78368b93e5db273f16539'),'gl':('GLinkDxe/GLinkDxe.efi','f8f9778affcfbadf0fcd7e279eda5e949064e73e0bc88b55ec10ffb5eab5cb72')}
blobs={k:(a.drivers/f).read_bytes() for k,(f,h) in paths.items()}
for k,b in blobs.items():assert hashlib.sha256(b).hexdigest()==paths[k][1]
def load(u,b,base):
 u.mem_map(base,0x100000);u.mem_write(base,b);pe=struct.unpack_from('<I',b,60)[0];off,n=struct.unpack_from('<II',b,pe+24+112+5*8);end=off+n
 while off<end:
  page,size=struct.unpack_from('<II',b,off)
  for at in range(off+8,off+size,2):
   x=struct.unpack_from('<H',b,at)[0]
   if x>>12:
    assert x>>12==10;pos=page+(x&4095);u.mem_write(base+pos,struct.pack('<Q',struct.unpack_from('<Q',b,pos)[0]+base))
  off+=size
for base in (0x40000000,0x140000000):
 for local,remote,expected in [(0,2,429),(2,0,443),(0,1,428),(1,0,435)]:
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);load(u,blobs['smp'],base)
  u.reg_write(UC_ARM64_REG_X0,local);u.reg_write(UC_ARM64_REG_X1,remote);u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0xf0000)
  u.emu_start(base+0x37c8,base+0xf0000,count=200);assert u.reg_read(UC_ARM64_REG_X0)==expected
  rows.append({'case':'native item direction','base':hex(base),'local':local,'remote':remote,'item':expected})
 for mode,dest,signal in [('send',3,2),('bad-destination',99,2),('bad-signal',3,8),('null-context',3,2)]:
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);load(u,blobs['gl'],base);ib=base+0x200000;load(u,blobs['ipc'],ib)
  def q(at,x):u.mem_write(at,struct.pack('<Q',x))
  # Execute actual native table setup, which derives logical-client8 -> index6.
  u.reg_write(UC_ARM64_REG_X0,base+0x52000);u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0xf0000)
  u.emu_start(ib+0x2b88,base+0xf0000,count=10000);assert u.reg_read(UC_ARM64_REG_PC)==base+0xf0000
  assert struct.unpack('<Q',u.mem_read(ib+0x7530,8))[0]==0x406000
  ctx=base+0x50000;q(base+0xd5b0,0 if mode=='null-context' else ctx);q(base+0xd5b8,ib+0x70a8);q(ctx,ib+0x7520)
  u.mem_map(0x406000,4096);u.mem_write(base+0x51000,struct.pack('<II',dest,signal));writes=[]
  def hook(uc,pc,n,data):
   assert pc not in (base+0x4dac,ib+0x22c4,ib+0x26dc),'unexpected IPC initialization / interrupt attach'
  def write(uc,access,address,size,value,data):
   if 0x406000<=address<0x407000:writes.append([hex(address),size,hex(value)])
  u.hook_add(UC_HOOK_CODE,hook);u.hook_add(UC_HOOK_MEM_WRITE,write)
  u.reg_write(UC_ARM64_REG_X0,base+0x51000);u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,base+0xf0000)
  u.emu_start(base+0x5128,base+0xf0000,count=3000);assert u.reg_read(UC_ARM64_REG_PC)==base+0xf0000
  result=u.reg_read(UC_ARM64_REG_X0)&0xffffffff
  assert result==(0 if mode=='send' else 0xfffffffd),(mode,hex(result))
  assert writes==([['0x40600c',4,'0x30002']] if mode=='send' else []),(mode,writes)
  rows.append({'case':mode,'base':hex(base),'nativeResult':hex(result),'MMIOWrites':writes,'extraInitialization':False})
print(json.dumps({'status':'PASS','scope':__doc__,'cases':rows},indent=2))

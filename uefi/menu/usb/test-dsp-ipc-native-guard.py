"""Run the compiled production guard against original ARM64-initialized IPCC data.
No hand-seeded runtime address. MMIO and interrupt delivery remain unmodeled.
"""
import argparse,hashlib,json,struct,subprocess,tempfile
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('drivers',type=Path);p.add_argument('--headers',type=Path,required=True);a=p.parse_args()
b=(a.drivers/'IPCCDxe/IPCCDxe.efi').read_bytes();assert hashlib.sha256(b).hexdigest()=='9a022d49174c555b3a298fbcbd1783df87154226cbc78368b93e5db273f16539'
source='''#include <Uefi.h>
static __attribute__((always_inline)) inline void cp(void *d,const void *s,UINTN n){for(UINTN i=0;i<n;i++)((UINT8 *)d)[i]=((const UINT8 *)s)[i];}
static __attribute__((always_inline)) inline int cmp(const void *a,const void *b,UINTN n){for(UINTN i=0;i<n;i++)if(((const UINT8 *)a)[i]!=((const UINT8 *)b)[i])return 1;return 0;}
#define CopyMem cp
#define CompareMem cmp
#include "Pad2DspIpcRoute.h"
EFI_STATUS route(const UINT8 *b,UINTN n,const UINT8 *p,UINT64 *e,UINT64 *a,UINT32 *l,UINT32 *i){return Pad2DspIpcRoute(b,n,p,e,a,l,i);}
'''
with tempfile.TemporaryDirectory() as tmp:
 c=Path(tmp)/'guard.c';o=Path(tmp)/'guard.o';c.write_text(source)
 subprocess.run(['clang','--target=aarch64-none-elf','-O2','-ffreestanding','-fno-builtin','-fno-stack-protector','-fshort-wchar','-I'+str(a.headers),'-I'+str(a.headers/'AArch64'),'-I'+str(Path(__file__).resolve().parent),'-c',str(c),'-o',str(o)],check=True)
 elf=o.read_bytes()
shoff=struct.unpack_from('<Q',elf,40)[0];ents,n,strings=struct.unpack_from('<HHH',elf,58)
sections=[struct.unpack_from('<IIQQQQIIQQ',elf,shoff+i*ents) for i in range(n)]
s=sections[strings];names=elf[s[4]:s[4]+s[5]];text=None
for s in sections:
 name=names[s[0]:].split(b'\0')[0]
 assert name not in (b'.rela.text',b'.rel.text'),'guard must be position-independent without unresolved relocations'
 if name==b'.text':text=elf[s[4]:s[4]+s[5]]
assert text
rows=[]
for base in (0x40000000,0x140000000):
 for mode in ('valid','wrong-runtime','wrong-header-pointer','wrong-clients-pointer','wrong-client-table','wrong-logical-client','short-image'):
  u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,b)
  pe=struct.unpack_from('<I',b,60)[0];off,size=struct.unpack_from('<II',b,pe+24+112+5*8);end=off+size
  while off<end:
   page,size=struct.unpack_from('<II',b,off)
   for at in range(off+8,off+size,2):
    r=struct.unpack_from('<H',b,at)[0]
    if r>>12:
     assert r>>12==10;pos=page+(r&4095);u.mem_write(base+pos,struct.pack('<Q',struct.unpack_from('<Q',b,pos)[0]+base))
   off+=size
  stop=base+0xf0000;u.reg_write(UC_ARM64_REG_X0,base+0x50000);u.reg_write(UC_ARM64_REG_SP,base+0xff000);u.reg_write(UC_ARM64_REG_LR,stop)
  u.emu_start(base+0x2b88,stop,count=10000);assert u.reg_read(UC_ARM64_REG_PC)==stop
  runtime=struct.unpack('<Q',u.mem_read(base+0x7530,8))[0];assert runtime==0x406000
  mutations={'wrong-runtime':0x7530,'wrong-header-pointer':0x75c0,'wrong-clients-pointer':0x7538,'wrong-client-table':0x7110,'wrong-logical-client':0x75cc}
  if mode in mutations:
   at=base+mutations[mode];v=bytes(u.mem_read(at,1));u.mem_write(at,bytes([v[0]^1]))
  code=base+0x60000;pin=base+0x70000;out=base+0x71000;u.mem_write(code,text);u.mem_write(pin,b[0x7110:0x7210])
  args=[base,0x8fff if mode=='short-image' else 0x9000,pin,out,out+8,out+16,out+20]
  for reg,value in zip([UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4,UC_ARM64_REG_X5,UC_ARM64_REG_X6],args):u.reg_write(reg,value)
  u.reg_write(UC_ARM64_REG_LR,stop);u.emu_start(code,stop,count=10000);assert u.reg_read(UC_ARM64_REG_PC)==stop
  result=u.reg_read(UC_ARM64_REG_X0);assert result==(0 if mode=='valid' else 0x8000000000000021),(mode,hex(result))
  expected,actual,local,index=struct.unpack('<QQII',u.mem_read(out,24))
  if mode=='valid':assert (expected,actual,local,index)==(0x406000,0x406000,8,6)
  rows.append({'case':mode,'base':hex(base),'nativeRuntime':hex(runtime),'status':hex(result)})
print(json.dumps({'status':'PASS','scope':__doc__,'cases':rows},indent=2))

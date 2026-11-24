#!/usr/bin/env python3
"""Replay actual native GetChannel: prove its write-owner success is not IRQ ownership.
Synthetic metadata only; no live firmware instance or device access.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM
from unicorn.arm64_const import *
PIN='4ced0343d77e2ba80369bed1df24a0bbae6ab36ccca1539dd7ba46f9234e94bf'
def run(blob,base,mode,read_route=False):
 u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,blob)
 config,bus,heads,records,owners,cap,out,end=[base+x for x in range(0x80000,0x88000,0x1000)]
 q=lambda a,n:u.mem_write(a,struct.pack('<Q',n))
 w=lambda a,n:u.mem_write(a,struct.pack('<H',n))
 q(base+0x7658,config);u.mem_write(base+0x72e8,b'\1');u.mem_write(config,b'\0')
 q(config+24,bus);q(bus+24,heads);q(bus+32,records);q(bus+40,owners);q(bus+48,cap)
 w(cap,4);w(cap+8,4)
 for i in range(4):w(owners+2*i,1<<i)
 w(heads+0x13*2,0)
 flags=0x20 if mode=='owned-irq' else 1 if mode=='other-writer' else 0
 u.mem_write(records,bytes([3,flags,0,0,0,4]))
 if mode=='other-irq':
  w(records+4,1);u.mem_write(records+6,bytes([3,0x21,0,0,0,4]))
 if mode=='cycle':w(records+4,0);u.mem_write(records+1,b'\1')
 u.reg_write(UC_ARM64_REG_SP,base+0x90000);u.reg_write(UC_ARM64_REG_LR,end)
 for reg,val in [(UC_ARM64_REG_X0,0),(UC_ARM64_REG_X1,3),(UC_ARM64_REG_X2,0x13),(UC_ARM64_REG_X3,out)]:u.reg_write(reg,val)
 if read_route:
  for reg,val in [(UC_ARM64_REG_X0,bus),(UC_ARM64_REG_X1,3),(UC_ARM64_REG_X2,0x13),(UC_ARM64_REG_X3,0),(UC_ARM64_REG_X4,out)]:u.reg_write(reg,val)
 u.emu_start(base+(0x3578 if read_route else 0x2d3c),end,count=10000)
 returned=u.reg_read(UC_ARM64_REG_PC)==end;status=u.reg_read(UC_ARM64_REG_X0) if returned else None
 expected=None if mode=='cycle' else 24 if mode=='other-writer' and not read_route else 0
 assert returned==(mode!='cycle') and status==expected,(mode,returned,status)
 return {'base':hex(base),'mode':mode,'routine':'read-route-3578' if read_route else 'get-channel-2d3c','returned_in_10000_instructions':returned,'native_status':status,'channel':struct.unpack('<H',u.mem_read(out,2))[0]}
def main():
 p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('--output',type=Path,required=True);a=p.parse_args()
 blob=a.binary.read_bytes();assert hashlib.sha256(blob).hexdigest()==PIN
 results=[run(blob,b,m,read) for b in (0x40000000,0x140000000) for m in ('owned-irq','no-irq','other-irq','other-writer','cycle') for read in (False,True)]
 a.output.write_text(json.dumps({'status':'PASS','sha256':PIN,'scope':'Actual native 2d3c/3578/3a7c/35e8 instructions with synthetic mapping, no tablet evidence','results':results},indent=2)+'\n')
 print('PASS: 20 native ownership/read-route cases; observer fallback grants no write/IRQ authority; cycles exhaust budget')
if __name__=='__main__':main()

#!/usr/bin/env python3
"""Run pinned native controller IRQ acknowledgement in a synthetic MMIO map.
No device access; MMIO effects and channel ownership are not hardware evidence.
"""
import argparse, hashlib, json, struct
from pathlib import Path
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_MEM_WRITE
from unicorn.arm64_const import UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_SP, UC_ARM64_REG_LR, UC_ARM64_REG_PC
PIN='4ced0343d77e2ba80369bed1df24a0bbae6ab36ccca1539dd7ba46f9234e94bf'
def run(blob,base,groups,bits,owner=0,bus=0):
    u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x100000);u.mem_write(base,blob)
    mmio=0x20000000;u.mem_map(mmio,0x200000)
    record,cap,end=base+0x80000,base+0x81000,base+0x82000
    q=lambda a,n:u.mem_write(a,struct.pack('<Q',n))
    d=lambda a,n:u.mem_write(a,struct.pack('<I',n))
    q(record,mmio);q(record+48,cap);u.mem_write(record+16,bytes([bus]))
    u.mem_write(cap+12,struct.pack('<H',groups))
    for g in range(groups):
        bitmap=sum(1<<(x%32) for x in bits if x//32==g)
        d(mmio+0xc0000+(owner<<12)+(bus<<16)+4*g,bitmap)
    expected=[]
    for apid in sorted(bits):
        assert apid//32<groups
        source=mmio+0x100104+(apid<<12);dest=source+4
        status=(1<<(apid%8))|0xabcd0000
        d(source,status);d(dest,0x12345600)
        expected.append({'address':hex(dest),'value':0x12345600|(status&255)})
    writes=[]
    def write(_,access,address,size,value,unused):
        if mmio<=address<mmio+0x200000:
            assert size==4
            writes.append({'address':hex(address),'value':value})
    u.hook_add(UC_HOOK_MEM_WRITE,write)
    u.reg_write(UC_ARM64_REG_X0,record);u.reg_write(UC_ARM64_REG_X1,owner)
    u.reg_write(UC_ARM64_REG_SP,base+0x90000);u.reg_write(UC_ARM64_REG_LR,end)
    u.emu_start(base+0x2ed4,end,count=100000)
    assert u.reg_read(UC_ARM64_REG_PC)==end and u.reg_read(UC_ARM64_REG_X0)==0
    assert writes==expected,(writes,expected)
    return {'base':hex(base),'groups':groups,'bits':bits,'owner':owner,'bus':bus,'writes':writes}
def main():
    p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('--output',type=Path,required=True);a=p.parse_args()
    blob=a.binary.read_bytes();assert hashlib.sha256(blob).hexdigest()==PIN
    results=[]
    for base in (0x40000000,0x140000000):
        for groups,bits in [(0,[]),(1,[]),(1,[0]),(1,[31]),(2,[0,31,32,63]),(24,[0,31,32,63])]:
            results.append(run(blob,base,groups,bits))
        results.append(run(blob,base,2,[1,33],owner=2,bus=1))
    a.output.write_text(json.dumps({'status':'PASS','sha256':PIN,'scope':'Actual native 2ed4 ARM instructions, synthetic controller registers; no runtime adapter or tablet evidence','results':results},indent=2)+'\n')
    print('PASS: %u native controller acknowledgement cases at two relocation bases'%len(results))
if __name__=='__main__':main()

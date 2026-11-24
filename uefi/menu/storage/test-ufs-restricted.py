#!/usr/bin/env python3
"""Execute the copied-driver adapter in Linux Unicorn, with no device access."""
import argparse
import hashlib
import json
import struct
from pathlib import Path
import pefile
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
import unicorn.arm64_const as r

P=argparse.ArgumentParser(description=__doc__)
P.add_argument('--directory',type=Path,required=True)
P.add_argument('--fixtures',type=Path,required=True)
A=P.parse_args()
B=(A.directory/'UFSDxe.discovery-only.efi').read_bytes()
MAN=json.loads((A.directory/'manifest.json').read_text())
assert hashlib.sha256(B).hexdigest()==MAN['outputSHA256']
FIX=json.loads(A.fixtures.read_text())['cases']
READ={'read10','test_unit_ready','wake_device','request_sense','inquiry',
      'read_device_descriptor','read_boot_lun_attribute','read_device_init_flag',
      'set_device_init_flag','nop'}
HOST,REQ,STOP,STACK=0x300000,0x301000,0x380000,0x4ff000
RESULT=[]


def machine(base):
    pe=pefile.PE(data=B)
    assert len(pe.sections)==4 and pe.sections[-1].Characteristics==0x60000020
    if base: pe.relocate_image(base)
    m=Uc(UC_ARCH_ARM64,UC_MODE_ARM)
    m.mem_map(base,pe.OPTIONAL_HEADER.SizeOfImage)
    m.mem_write(base,pe.get_memory_mapped_image())
    m.mem_map(0x300000,0x200000)
    m.reg_write(r.UC_ARM64_REG_CPACR_EL1,3<<20)
    m.reg_write(r.UC_ARM64_REG_SP,STACK)
    m.reg_write(r.UC_ARM64_REG_X30,STOP)
    for i in range(19,30): m.reg_write(getattr(r,f'UC_ARM64_REG_X{i}'),0x987000+i)
    return m


for base in (0,0x80000000):
    for case in FIX:
        m=machine(base); m.mem_write(REQ,bytes.fromhex(case['requestHex']))
        m.reg_write(r.UC_ARM64_REG_X0,HOST); m.reg_write(r.UC_ARM64_REG_X1,REQ)
        arrived=[]
        def boundary(m,pc,size,data):
            if pc in (base+0x105c0,STOP): arrived.append(pc); m.emu_stop()
        m.hook_add(UC_HOOK_CODE,boundary)
        m.emu_start(base+0x105bc,STOP+4,count=10000)
        allowed=case['name'] in READ
        assert arrived==[base+0x105c0 if allowed else STOP],case['name']
        for i in range(19,30): assert m.reg_read(getattr(r,f'UC_ARM64_REG_X{i}'))==0x987000+i
        assert m.reg_read(r.UC_ARM64_REG_SP)==STACK-(48 if allowed else 0)
        if allowed:
            assert m.reg_read(r.UC_ARM64_REG_X0)==HOST and m.reg_read(r.UC_ARM64_REG_X1)==REQ
            assert bytes(m.mem_read(STACK-48,16))==struct.pack('<QQ',0x987000+29,STOP)
        else: assert m.reg_read(r.UC_ARM64_REG_W0)==0xffffffea
        RESULT.append(dict(test=case['name'],base=hex(base),allowed=allowed))
    for entry,expected in [(0x15a4,0x8000000000000008),(0x331c,0x8000000000000008),
                           (0x5198,0x8000000000000008),(0x9d90,0x8000000000000003),
                           (0x48b8,0x8000000000000003),(0xc224,0xffffffff)]:
        m=machine(base); m.emu_start(base+entry,STOP,count=16)
        assert m.reg_read(r.UC_ARM64_REG_PC)==STOP
        assert m.reg_read(r.UC_ARM64_REG_X0)==expected
        assert m.reg_read(r.UC_ARM64_REG_SP)==STACK
        RESULT.append(dict(test='early status',entry=hex(entry),base=hex(base)))
    for flag in (0,1,255):
        m=machine(base); m.mem_write(REQ+5,bytes([flag])); m.reg_write(r.UC_ARM64_REG_X1,REQ)
        m.emu_start(base+0x11314,STOP if flag else base+0x11318,count=16)
        assert m.reg_read(r.UC_ARM64_REG_PC)==(STOP if flag else base+0x11318)
        assert m.reg_read(r.UC_ARM64_REG_SP)==STACK-(0 if flag else 80)
        if flag: assert m.reg_read(r.UC_ARM64_REG_W0)==0xffffffea
        RESULT.append(dict(test='reject async before allocation',flag=flag,base=hex(base)))
    m=machine(base)
    m.mem_write(REQ+8,struct.pack('<Q',HOST))
    m.reg_write(r.UC_ARM64_REG_X2,REQ);m.reg_write(r.UC_ARM64_REG_X5,0xdead)
    m.reg_write(r.UC_ARM64_REG_X8,STOP)
    m.emu_start(base+0x41cc,STOP,count=20)
    assert m.reg_read(r.UC_ARM64_REG_PC)==STOP and m.reg_read(r.UC_ARM64_REG_X5)==0
    assert bytes(m.mem_read(HOST+7,1))==b'\x01'
    RESULT.append(dict(test='readonly BlockIo and DevicePath only',base=hex(base)))
    m=machine(base);m.emu_start(base+0x4228,base+0x45e4,count=16)
    assert m.reg_read(r.UC_ARM64_REG_PC)==base+0x45e4
    assert m.reg_read(r.UC_ARM64_REG_X21)==base+0x20000
    RESULT.append(dict(test='skip RPMB secure listeners and async events',base=hex(base)))

# Run original constructor error paths through the real adapter. Explicit stubs:
# memset, slot reservation, logging, slot release. No controller activity.
# Each denied synchronous request must return an error and release exactly once.
for entry,name,extra in [(0xeef4,'write attribute',{}),
                         (0xeb34,'set poweron WP',{9:b'\x03'}),
                         (0xeb34,'set purge',{9:b'\x06'})]:
    m=machine(0);m.mem_write(REQ,struct.pack('<Q',HOST));m.mem_write(REQ+12,struct.pack('<I',2))
    for at,v in extra.items():m.mem_write(REQ+at,v)
    m.reg_write(r.UC_ARM64_REG_X0,REQ);m.reg_write(r.UC_ARM64_REG_X1,1)
    calls=[]
    def services(m,pc,size,data):
        if pc==0x13acc:
            n=m.reg_read(r.UC_ARM64_REG_X2); assert n<=4096
            m.mem_write(m.reg_read(r.UC_ARM64_REG_X0),bytes([m.reg_read(r.UC_ARM64_REG_X1)&255])*n)
        elif pc==0x11314:
            m.mem_write(m.reg_read(r.UC_ARM64_REG_X1),bytes(200));m.reg_write(r.UC_ARM64_REG_X0,0)
            calls.append('reserve')
        elif pc==0x10954:calls.append('release')
        elif pc==0xe73c:calls.append('log')
        elif pc==0x105c0:raise AssertionError('denied request reached transport')
        else:return
        m.reg_write(r.UC_ARM64_REG_PC,m.reg_read(r.UC_ARM64_REG_X30))
    m.hook_add(UC_HOOK_CODE,services)
    m.emu_start(entry,STOP,count=10000)
    assert m.reg_read(r.UC_ARM64_REG_PC)==STOP
    assert m.reg_read(r.UC_ARM64_REG_W0)==0xffffffea,(name,calls)
    assert calls.count('reserve')==1 and calls.count('release')==1,(name,calls)
    RESULT.append(dict(test='constructor denial cleanup',name=name,calls=calls))

if MAN.get('readOnlyNoopFlush'):
    for base in (0, 0x10000000):
        m=machine(base)
        executed=[]
        m.hook_add(UC_HOOK_CODE,lambda m,pc,size,data: executed.append(pc))
        # Invalid pointer deliberately proves no context/MMIO is accessed.
        m.reg_write(r.UC_ARM64_REG_X0,0xdeadbeef)
        m.emu_start(base+0x1664,STOP,count=8)
        assert m.reg_read(r.UC_ARM64_REG_X0)==0
        assert m.reg_read(r.UC_ARM64_REG_SP)==STACK
        assert executed==[base+0x1664,base+0x1668]
        RESULT.append(dict(test='read-only flush returns success without device access',base=hex(base)))

report=dict(result='PASS',cases=RESULT,binarySHA256=MAN['outputSHA256'],
            scope='Actual adapter instructions, relocations, early rejects, restricted install arguments and synchronous cleanup. Hardware/MMIO and firmware dispatch untested.')
(A.directory/'replay-result.json').write_text(json.dumps(report,indent=2)+'\n')
print(f'PASS: {len(RESULT)} copied-driver adapter replay checks')

#!/usr/bin/env python3
"""Replay native GPIO-input wrapper and legacy DAL path with modeled boundaries.

Wrapper cases model DAL input; route cases execute the DAL adapter and model
GPIO-handle claim and input boundaries. This establishes argument/result
handling, not physical pin readability or mux
configuration. No native TLMM startup, configuration method or MMIO executes.
"""
import argparse,hashlib,json,struct,uuid
from pathlib import Path
import pefile
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_PC,UC_ARM64_REG_SP,UC_ARM64_REG_LR,UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3
DIGEST='883bd3b3dcc4a6b59c0a37c4af5ea30faed829190e788c5dd119adae676f5349'
ERR=1<<63

def run(image,base,pin,mode):
    pe=pefile.PE(data=image);pe.relocate_image(base)
    u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x40000)
    u.mem_write(base,pe.get_memory_mapped_image())
    def q(o,v):u.mem_write(base+o,struct.pack('<Q',v))
    q(0xa368,0 if mode=='no-handle' else base+0x20000)
    q(0x20008,base+0x21000);q(0x21060,base+0x22000)
    q(0x23000,0x8877665544332211)
    u.mem_write(base+0x2e000,b'\xa5'*0x1000)
    before=bytes(u.mem_read(base,0x40000));calls=[]
    def hook(uc,pc,size,data):
        if pc==base+0x30000:uc.emu_stop()
        elif pc==base+0x22000:
            args=[uc.reg_read(r) for r in [UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2]]
            assert args[0:2]==[base+0x20000,pin << 4]
            assert base+0x2e000<=args[2]<base+0x2f000
            calls.append(args[:2])
            if mode!='error-no-output':
                val={'low':0,'high':1,'noncanonical-high':0x80000000,'error-output':0}.get(mode,0)
                uc.mem_write(args[2],struct.pack('<I',val))
            uc.reg_write(UC_ARM64_REG_X0,1 if mode.startswith('error') else 0)
            uc.reg_write(UC_ARM64_REG_PC,uc.reg_read(UC_ARM64_REG_LR))
    u.hook_add(UC_HOOK_CODE,hook)
    for r,v in [(UC_ARM64_REG_X0,pin << 4),(UC_ARM64_REG_X1,base+0x23000),
                (UC_ARM64_REG_SP,base+0x2f000),(UC_ARM64_REG_LR,base+0x30000)]:u.reg_write(r,v)
    u.emu_start(base+0x15bc,base+0x30004,count=1000)
    assert u.reg_read(UC_ARM64_REG_PC)==base+0x30000
    status=u.reg_read(UC_ARM64_REG_X0);out=struct.unpack('<Q',u.mem_read(base+0x23000,8))[0]
    expected=(ERR|3) if mode.startswith('error') or mode=='no-handle' else 0
    assert status==expected
    if mode=='no-handle':assert out==0x8877665544332211 and not calls
    else:
        boolean=int(mode in ['high','noncanonical-high','error-no-output'])
        assert out==0x8877665500000000|boolean
        assert len(calls)==1
    after=bytes(u.mem_read(base,0x40000));changed=[i for i,(a,b) in enumerate(zip(before,after)) if a!=b]
    assert all(0x23000<=i<0x23004 or 0x2e000<=i<0x2f000 for i in changed)
    return {'base':hex(base),'pin':pin,'case':mode,'status':hex(status),'result_and_canary':hex(out),'dal_calls':len(calls)}

def route(image,base,pin,mode):
    pe=pefile.PE(data=image);pe.relocate_image(base)
    u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x40000)
    u.mem_write(base,pe.get_memory_mapped_image())
    def q(o,v):u.mem_write(base+o,struct.pack('<Q',v))
    q(0xa368,base+0x20000);q(0x20008,base+0x87f0)
    q(0x20010,base+0x20500);q(0xa798,base+0x20800)
    q(0x23000,0x8877665544332211)
    u.mem_write(base+0x2e000,b'\xa5'*0x1000)
    before=bytes(u.mem_read(base,0x40000));calls=[]
    def hook(uc,pc,size,data):
        if pc==base+0x30000:uc.emu_stop()
        elif pc==base+0x46c8:
            args=[uc.reg_read(r) for r in [UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3]]
            assert args[:3]==[base+0x20800,pin,1]
            calls.append('claim')
            if mode!='claim-failure':uc.mem_write(args[3],struct.pack('<I',0x40010002))
            uc.reg_write(UC_ARM64_REG_X0,int(mode=='claim-failure'))
            uc.reg_write(UC_ARM64_REG_PC,uc.reg_read(UC_ARM64_REG_LR))
        elif pc==base+0x4950:
            assert [uc.reg_read(r) for r in [UC_ARM64_REG_X0,UC_ARM64_REG_X1]]==[base+0x20800,0x40010002]
            calls.append('read')
            if mode!='read-failure':
                val={'low':0,'high':1,'noncanonical-high':2}[mode]
                uc.mem_write(uc.reg_read(UC_ARM64_REG_X2),struct.pack('<I',val))
            uc.reg_write(UC_ARM64_REG_X0,int(mode=='read-failure'))
            uc.reg_write(UC_ARM64_REG_PC,uc.reg_read(UC_ARM64_REG_LR))
    u.hook_add(UC_HOOK_CODE,hook)
    for r,v in [(UC_ARM64_REG_X0,(pin<<4)|3),(UC_ARM64_REG_X1,base+0x23000),
                (UC_ARM64_REG_SP,base+0x2f000),(UC_ARM64_REG_LR,base+0x30000)]:u.reg_write(r,v)
    u.emu_start(base+0x15bc,base+0x30004,count=2000)
    assert u.reg_read(UC_ARM64_REG_PC)==base+0x30000
    error=mode.endswith('failure');status=u.reg_read(UC_ARM64_REG_X0)
    assert status==((ERR|3) if error else 0)
    out=struct.unpack('<Q',u.mem_read(base+0x23000,8))[0]
    assert out==0x8877665500000000|int(error or mode=='high')
    assert calls==(['claim'] if mode=='claim-failure' else ['claim','read'])
    after=bytes(u.mem_read(base,0x40000))
    changed=[i for i,(a,b) in enumerate(zip(before,after)) if a!=b]
    assert all(0x23000<=i<0x23004 or 0x2e000<=i<0x2f000 for i in changed)
    return {'base':hex(base),'pin':pin,'case':mode,'status':hex(status),
            'result_and_canary':hex(out),'modeled_boundaries':calls}

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('image',type=Path);a=p.parse_args()
    b=a.image.read_bytes();assert hashlib.sha256(b).hexdigest()==DIGEST
    pe=pefile.PE(data=b)
    assert str(uuid.UUID(bytes_le=pe.get_data(0xa068,16)))=='ad9aec18-7bf0-4809-9e96-3012309f3df7'
    assert struct.unpack('<Q',pe.get_data(0xa0f8,8))[0]==1
    assert struct.unpack('<Q',pe.get_data(0xa110,8))[0]==0x15bc
    modes=['low','high','noncanonical-high','error-output','error-no-output','no-handle']
    results=[run(b,base,pin,mode) for base in [0x40000000,0x80000000,0x140000000] for pin in [48,162] for mode in modes]
    routes=[route(b,base,pin,mode) for base in [0x40000000,0x80000000,0x140000000] for pin in [48,162] for mode in ['low','high','noncanonical-high','claim-failure','read-failure']]
    print(json.dumps({'route_case_count':len(routes),'route_cases':routes,'status':'PASS','scope':__doc__,'image_sha256':DIGEST,'case_count':len(results),'cases':results},indent=2))
if __name__=='__main__':main()

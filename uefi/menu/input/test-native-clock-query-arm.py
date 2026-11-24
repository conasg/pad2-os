#!/usr/bin/env python3
"""Native clock query replay: modeled HAL results and resource-request boundary.

No hardware/register reads or real resource requests. Native public wrapper,
class routing, query body and HAL dispatch execute unchanged from selected PE.
"""
import argparse,hashlib,json,struct
from pathlib import Path
import pefile
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_PC,UC_ARM64_REG_SP,UC_ARM64_REG_LR,UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2
SHA='70de2caedee82d958e4fdea573e05708cf4e4087dea2ebe07d0c81ecd596e4bb';ERR=1<<63

def run(image,base,slot,mode,value):
    pe=pefile.PE(data=image);pe.relocate_image(base)
    u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x80000);u.mem_write(base,pe.get_memory_mapped_image())
    def q(o,v):u.mem_write(base+o,struct.pack('<Q',v))
    def w(o,v):u.mem_write(base+o,struct.pack('<I',v))
    q(0x35818,base+0x50000);q(0x35728,0 if mode=='null-client' else base+0x51000)
    q(0x50020,0 if mode=='no-table' else base+0x52000);w(0x50028,1)
    # record+18 is the HAL clock descriptor; descriptor+20 is its ops table.
    q(0x52038,0 if mode=='missing-hal-ops' else base+0x54000)
    q(0x54010,0 if mode=='missing-hal-method' else base+0x56000)
    q(0x54018,0 if mode=='missing-hal-method' else base+0x56004)
    if mode in ['resource-ok','resource-error','domain-counted']:
        q(0x52008,base+0x53000);w(0x5300c,1)
        if mode=='domain-counted':u.mem_write(base+0x53040,struct.pack('<HH',1,0))
    if mode=='stub':u.mem_write(base+0x5006d,b'\x08')
    u.mem_write(base+0x55000,b'\xa5'*8)
    trace=[]
    def hook(uc,pc,size,data):
        if pc==base+0x70000:uc.emu_stop()
        elif pc in [base+0x56000,base+0x56004]:
            assert pc==base+(0x56000 if slot==3 else 0x56004)
            assert uc.reg_read(UC_ARM64_REG_X0)==base+0x52018
            trace.append({'boundary':'HAL','result':value})
            uc.reg_write(UC_ARM64_REG_X0,value)
            uc.reg_write(UC_ARM64_REG_PC,uc.reg_read(UC_ARM64_REG_LR))
        elif pc==base+0xa018:
            assert uc.reg_read(UC_ARM64_REG_X0)==1
            assert uc.reg_read(UC_ARM64_REG_X1)==base+0x53044
            ptr=uc.reg_read(UC_ARM64_REG_X2)
            request=struct.unpack('<I',uc.mem_read(ptr,4))[0]
            trace.append({'boundary':'resource-request','request':request,'modeled_result':-1 if mode=='resource-error' else 0})
            uc.reg_write(UC_ARM64_REG_X0,0xffffffff if mode=='resource-error' else 0)
            uc.reg_write(UC_ARM64_REG_PC,uc.reg_read(UC_ARM64_REG_LR))
    u.hook_add(UC_HOOK_CODE,hook)
    identifier={'wrong-class':0x60000,'bad-index':0x10001}.get(mode,0x10000)
    for r,v in [(UC_ARM64_REG_X0,base+0x20108),(UC_ARM64_REG_X1,identifier),
                (UC_ARM64_REG_X2,0 if mode=='null-output' else base+0x55000),
                (UC_ARM64_REG_SP,base+0x7f000),(UC_ARM64_REG_LR,base+0x70000)]:u.reg_write(r,v)
    start=0x15a4 if slot==3 else 0x15e4
    before=bytes(u.mem_read(base,0x80000))
    u.emu_start(base+start,base+0x70004,count=5000)
    assert u.reg_read(UC_ARM64_REG_PC)==base+0x70000
    status=u.reg_read(UC_ARM64_REG_X0);out=bytes(u.mem_read(base+0x55000,8))
    expected=(ERR|3) if mode=='wrong-class' else (ERR|2) if mode in ['bad-index','null-client','null-output','no-table'] else 0
    assert status==expected,(mode,hex(status),hex(expected))
    if mode=='stub' or expected:assert out==b'\xa5'*8 and not trace
    else:
        present=mode not in ['missing-hal-ops','missing-hal-method']
        assert out==bytes([int(bool(value&255)) if present else 0])+b'\xa5'*7
        if mode in ['resource-ok','resource-error']:
            assert [x['boundary'] for x in trace]==['resource-request','HAL','resource-request']
            assert [x['request'] for x in trace if 'request'in x]==[48,0]
        elif present:assert len(trace)==1 and trace[0]['boundary']=='HAL'
        else:assert not trace
    after=bytes(u.mem_read(base,0x80000));changed=[i for i,(a,b) in enumerate(zip(before,after)) if a!=b]
    assert all(i==0x55000 or 0x7e000<=i<0x7f000 for i in changed)
    return {'base':hex(base),'slot':slot,'case':mode,'modeled_hal_result':value,'status':hex(status),'result_and_canary':out.hex(),'trace':trace}

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('image',type=Path);a=p.parse_args();b=a.image.read_bytes();assert hashlib.sha256(b).hexdigest()==SHA
    modes=['direct','resource-ok','resource-error','domain-counted','stub','wrong-class','bad-index','null-client','null-output','no-table','missing-hal-ops','missing-hal-method']
    r=[run(b,base,slot,mode,value) for base in [0x40000000,0x80000000,0x140000000] for slot in [3,4] for mode in modes for value in [0,1,256]]
    print(json.dumps({'status':'PASS','scope':__doc__,'image_sha256':SHA,'case_count':len(r),'cases':r},indent=2))
if __name__=='__main__':main()

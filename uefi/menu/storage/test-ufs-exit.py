#!/usr/bin/env python3
"""Bounded original ExitBootServices callback replay; no device/controller I/O.
Linux Unicorn. Reuse the restricted-driver replay machine and its existing tests.
"""
import runpy,sys,struct,json
from pathlib import Path
here=Path(__file__).resolve().parent
ns=runpy.run_path(str(here/'test-ufs-restricted.py'))
m=ns['machine'](0);r=ns['r'];STOP=ns['STOP'];HOST=ns['HOST']
handles=[]
for i in range(7):
    handle=0x310000+i*0x100;handles.append(handle)
    m.mem_write(handle,struct.pack('<Q',HOST))
    m.mem_write(handle+8,bytes([240,0,i if i<6 else 0xd0,0]))
    m.mem_write(handle+12,struct.pack('<I',273779115))
    if i<6:
        media=0x320000+i*0x100
        m.mem_write(media+24,struct.pack('<Q',61305855))
        m.mem_write(0x1e430+i*576,struct.pack('<Q',handle))
        m.mem_write(0x1e440+i*576,struct.pack('<Q',media))
m.mem_write(0x1f630,struct.pack('<Q',handles[6]))
requests=[];calls=[]
def hook(m,pc,size,data):
    if pc==0x105bc:
        req=bytes(m.mem_read(m.reg_read(r.UC_ARM64_REG_X1),200))
        requests.append({'opcode':req[92],'lun':req[74],'operand4':req[96]})
        return # Execute actual patched classifier/gate.
    if pc==0x105c0:raise AssertionError('Exit callback reached transport')
    if pc==0x13acc:
        count=m.reg_read(r.UC_ARM64_REG_X2);assert count<=4096
        m.mem_write(m.reg_read(r.UC_ARM64_REG_X0),bytes([m.reg_read(r.UC_ARM64_REG_X1)&255])*count)
    elif pc==0x11314:
        m.mem_write(m.reg_read(r.UC_ARM64_REG_X1),bytes(200));m.reg_write(r.UC_ARM64_REG_X0,0)
        calls.append('reserve')
    elif pc==0x10954:calls.append('release')
    elif pc in (0xe73c,0x6e70):calls.append('log')
    elif pc==0x6984:
        m.mem_write(m.reg_read(r.UC_ARM64_REG_X1),b'LA\0');m.reg_write(r.UC_ARM64_REG_X0,0)
    elif pc==0x813c:m.reg_write(r.UC_ARM64_REG_X0,1) # non-WP branch, requests device sleep
    else:return
    m.reg_write(r.UC_ARM64_REG_PC,m.reg_read(r.UC_ARM64_REG_X30))
m.hook_add(ns['UC_HOOK_CODE'],hook)
m.emu_start(0x3a78,STOP,count=100000)
assert m.reg_read(r.UC_ARM64_REG_PC)==STOP
assert [x['opcode'] for x in requests]==[0x35]*6+[0x1b],requests
assert requests[-1]['operand4']==0x30
assert calls.count('reserve')==calls.count('release')==7
report={'result':'PASS','requestsDeniedBeforeTransport':requests,
        'reservationsReleased':7,'noTransportReached':True,
        'limits':'Explicit mocks for allocation, logs and OsTypeString. Does not establish controller idle or Linux takeover on hardware.'}
(ns['A'].directory/'exit-callback-replay.json').write_text(json.dumps(report,indent=2)+'\n')
print('PASS: six cache flushes and power mode 3 denied before transport; all reservations released')

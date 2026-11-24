#!/usr/bin/env python3
"""Replay actual pinned GLink TX/intent-selection instructions, not hardware.

Allocation/free, channel acquisition/release, locking and payload transport
are modeled. The native public wrapper, descriptor creation, TX dispatcher,
intent selection/removal and pending-list insertion execute unchanged.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *


def replay(image,base,mode,packet_bytes=12):
    u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x40000);u.mem_write(base,image)
    channel,xport,core,intents,node,packet,allocated,result=[base+0x20000+i*0x1000 for i in range(8)]
    end=base+0x30000;u.mem_write(end,b'\xc0\x03\x5f\xd6')
    q=lambda at,value:u.mem_write(at,struct.pack('<Q',value))
    word=lambda at:struct.unpack('<Q',u.mem_read(at,8))[0]
    q(channel+104,xport);q(channel+72,intents);q(xport+160,core);q(core+136,base+0x3974);q(xport+96,base+0x5884)
    data=struct.pack('<III',0x800a,1,0x47) if packet_bytes==12 else struct.pack('<6I',0x800a,1,0x32,0,22,0) if packet_bytes==24 else struct.pack('<7I',0x800a,2,4,0,0,0,0);u.mem_write(packet,data)
    if mode in ('too-small','available','payload-error'):
        q(intents+40,node);q(intents+48,node);u.mem_write(intents+56,struct.pack('<I',1))
        q(node+24,8 if mode=='too-small' else packet_bytes+4);u.mem_write(node+48,struct.pack('<I',0x42));q(node+96,0x1234)
    stats={'allocations':0,'frees':0,'payload_calls':0,'reference_releases':0,'selector_entries':0,'no_intent_returns':0}
    def ret(value=0):u.reg_write(UC_ARM64_REG_X0,value);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
    def hook(_,pc,size,unused):
        if pc==end:u.emu_stop()
        elif pc==base+0x49ac:
            assert u.reg_read(UC_ARM64_REG_X0)==channel;ret(0 if mode=='closed' else 1)
        elif pc==base+0x4f10:
            assert u.reg_read(UC_ARM64_REG_X0)==88;stats['allocations']+=1;ret(0 if mode=='allocation-failure' else allocated)
        elif pc==base+0x4f68:
            assert u.reg_read(UC_ARM64_REG_X0)==allocated;stats['frees']+=1;ret()
        elif pc==base+0x4120:stats['reference_releases']+=1;ret()
        elif pc in tuple(base+n for n in (0x4ec0,0x4ec8,0x4e40,0x4e48)):ret()
        elif pc==base+0x3208:stats['selector_entries']+=1
        elif pc==base+0x30f4:stats['no_intent_returns']+=1
        elif pc==base+0x5884:
            stats['payload_calls']+=1;assert u.reg_read(UC_ARM64_REG_X0)==xport
            assert u.reg_read(UC_ARM64_REG_X2)==allocated and word(allocated+8)==packet and word(allocated+32)==packet_bytes
            assert bytes(u.mem_read(packet,packet_bytes))==data and word(intents+64)==node
            if mode=='payload-error':ret((1<<32)-11)
            else:q(allocated+40,0);ret()
    u.hook_add(UC_HOOK_CODE,hook);u.reg_write(UC_ARM64_REG_SP,base+0x3f000);u.reg_write(UC_ARM64_REG_LR,end)
    for reg,value in [(UC_ARM64_REG_X0,0 if mode=='null-channel' else channel),(UC_ARM64_REG_X1,0x47),(UC_ARM64_REG_X2,packet),(UC_ARM64_REG_X3,packet_bytes),(UC_ARM64_REG_X4,0),(UC_ARM64_REG_X5,result)]:u.reg_write(reg,value)
    u.emu_start(base+0x1644,end+4,count=20000);assert u.reg_read(UC_ARM64_REG_PC)==end
    native=struct.unpack('<i',u.mem_read(result,4))[0];status=u.reg_read(UC_ARM64_REG_X0)
    expected={'empty':-5,'too-small':-5,'available':0,'payload-error':-11,'closed':-6,'null-channel':-1,'allocation-failure':-3}[mode]
    assert native==expected and status==(0 if not native else (1<<63)|33)
    assert stats['payload_calls']==(1 if mode in ('available','payload-error') else 0)
    assert stats['no_intent_returns']==(1 if mode in ('empty','too-small') else 0)
    assert stats['frees']==(1 if mode in ('empty','too-small','available','payload-error') else 0)
    if mode in ('empty','too-small'):assert word(intents+64)==0
    assert u.reg_read(UC_ARM64_REG_SP)==base+0x3f000
    return {'packetBytes':packet_bytes,'base':hex(base),'mode':mode,'status':hex(status),'native':native,**stats}


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('--all-packet-sizes',action='store_true');a=p.parse_args();image=a.binary.read_bytes()
    assert hashlib.sha256(image).hexdigest()=='f8f9778affcfbadf0fcd7e279eda5e949064e73e0bc88b55ec10ffb5eab5cb72'
    cases=[replay(image,base,mode,packet_bytes) for packet_bytes in ((12,24,28) if a.all_packet_sizes else (12,)) for base in (0x40000000,0x80000000,0x140000000) for mode in ('empty','too-small','available','payload-error','closed','null-channel','allocation-failure')]
    print(json.dumps({'status':'PASS','count':len(cases),'cases':cases,'scope':__doc__},indent=2))


if __name__=='__main__':main()

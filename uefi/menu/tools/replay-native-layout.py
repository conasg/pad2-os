#!/usr/bin/env python3
"""Bounded original-ABL loading gates. Requires pefile and Unicorn (Linux host).

Not complete firmware execution: supplies the saved kernel window and modeled
ancillary sizes. Does not execute DT selection, USB, secure apps or hardware.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import zlib
import pefile
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_SP, UC_ARM64_REG_X28, UC_ARM64_REG_PC, UC_ARM64_REG_X25

PINS = {
    'abl': '04c84f18a821c64201de592e9e5349c97c5ad4f3cefcf115292bef9b2ca20ea8',
    'gzip': 'd1ff604c2f921e71a87b3d06ed0ad16fd63ab2a161e19ef13b3739b5b9efc1f8',
    'failed_raw': '6d14677cb8f6d7da5a848749adbc4f84f155d86a6e5cb209a6b150da1446b64f',
}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['abl','gzip','failed-raw','candidate']:
        p.add_argument('--'+name,type=Path,required=True)
    args = p.parse_args()
    for name, digest in PINS.items():
        if hashlib.sha256(getattr(args,name).read_bytes()).hexdigest() != digest:
            p.error('not the recorded reference: '+name)
    mapped = pefile.PE(str(args.abl)).get_memory_mapped_image()
    rows = []
    for path in [args.gzip,args.failed_raw,args.candidate]:
        image = path.read_bytes()
        if image[:8] != b'ANDROID!' or len(image) < 4096:
            p.error('invalid boot wrapper: '+str(path))
        size = struct.unpack_from('<I',image,8)[0]
        if size > len(image)-4096:
            p.error('truncated kernel')
        kernel = image[4096:4096+size]
        compressed = kernel[:2] == b'\x1f\x8b'
        raw = zlib.decompress(kernel,31) if compressed else kernel
        if raw[56:60] != b'ARM\x64':
            p.error('expected ARM64 container')
        for ancillary in [0,64*1024**2]:
            u = Uc(UC_ARCH_ARM64,UC_MODE_ARM)
            d,s,h = 0x2000000,0x3000000,0x4000000
            u.mem_map(0,0x100000);u.mem_write(0,mapped)
            u.mem_map(d,0x10000);u.mem_map(s,0x20000)
            sp=s+0x10000
            u.reg_write(UC_ARM64_REG_SP,sp);u.reg_write(UC_ARM64_REG_X28,d+0x2000)
            u.mem_write(d+0x1000,raw[:64]);u.mem_write(d+0x2200,struct.pack('<QQ',0xa8000000,0x10000000))
            u.mem_write(sp+128,struct.pack('<Q',d));u.mem_write(sp+248,struct.pack('<I',4096))
            u.mem_write(sp+288,struct.pack('<I',ancillary));u.mem_write(sp+338,bytes([compressed]))
            def stop(machine,pc,size,user):
                if pc in (0x76fc,0x777c,0x7a30,0x7a64):machine.emu_stop()
            u.hook_add(UC_HOOK_CODE,stop)
            u.emu_start(0x7530,h,count=100)
            load=struct.unpack('<Q',u.mem_read(sp+184,8))[0]
            limit=struct.unpack('<Q',u.mem_read(sp+208,8))[0]
            first=u.reg_read(UC_ARM64_REG_PC)==0x76fc
            second=None
            if first:
                u.reg_write(UC_ARM64_REG_X25,d+0x1000)
                u.emu_start(0x7a18,h,count=30)
                second=u.reg_read(UC_ARM64_REG_PC)==0x7a64
            expected=path!=args.failed_raw
            if first!=expected or (first and not second) or (expected and load!=0xa8080000):
                raise RuntimeError('native comparison gate failed for '+str(path))
            rows.append({'image':path.name,'sha256':hashlib.sha256(image).hexdigest(),
                         'gzip':compressed,'ancillaryBytes':ancillary,'load':hex(load),
                         'kernelLimit':hex(limit),'addressGatePass':first,'imageSpanGatePass':second})
    print(json.dumps({'scope':__doc__,'results':rows},indent=2))


if __name__=='__main__':main()

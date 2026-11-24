#!/usr/bin/env python3
"""Build an OFFLINE-ONLY synchronous read-discovery derivative of pinned UFSDxe.

Does not install anything. Hardware initialization/quiescence still requires
qualification. The command gate is not a DMA isolation or media bounds proof.
"""
import argparse
import hashlib
import json
import struct
import subprocess
from pathlib import Path

PIN = '964ee3a32a8825a78ae4567413bafe188bb6242eed82a3a63976217bcc1b2276'
BASE = 0x23000


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--binary', type=Path, required=True)
    p.add_argument('--output-dir', type=Path, required=True)
    a = p.parse_args()
    original = a.binary.read_bytes()
    assert hashlib.sha256(original).hexdigest() == PIN
    a.output_dir.mkdir(parents=True, exist_ok=False)
    src = Path(__file__).resolve().parent
    c = a.output_dir/'gate.c'
    c.write_text('#include "Pad2UfsReadPolicy.h"\n'
                 'int classify(const unsigned char *p) { return Pad2UfsClassifyRequest(p,200); }\n')
    asm = a.output_dir/'gate.S'
    asm.write_text(''' .text
 .global gate
gate:
 stp x29,x30,[sp,#-32]!
 stp x0,x1,[sp,#16]
 mov x0,x1
 bl classify
 cbz w0,deny
 ldp x0,x1,[sp,#16]
 ldp x29,x30,[sp],#32
 stp x29,x30,[sp,#-48]!
 b submit_resume
deny:
 ldp x0,x1,[sp,#16]
 ldp x29,x30,[sp],#32
 mov w0,#-22
 ret
 .balign 16
 .global install_lun
install_lun:
 ldr x9,[x2,#8]
 mov w10,#1
 strb w10,[x9,#7] // EFI_BLOCK_IO_MEDIA.ReadOnly
 mov x5,xzr       // terminate after BlockIo and DevicePath protocol pairs
 blr x8
 b install_resume
 .balign 16
 .global init_tail
init_tail:
 adrp x21,boot_services_page
 b init_resume
 .balign 16
 .global reserve_sync
reserve_sync:
 ldrb w8,[x1,#5]
 cbnz w8,no_async
 sub sp,sp,#80
 b reserve_resume
no_async:
 mov w0,#-22
 ret
''')
    link = a.output_dir/'gate.ld'
    link.write_text('''SECTIONS {
 . = 0x23000; .text : { *(.text) *(.text.*) *(.rodata*) }
 /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
 submit_resume = 0x105c0; install_resume = 0x41d0;
 init_resume = 0x45e4; boot_services_page = 0x20000;
 reserve_resume = 0x11318;
}
''')
    for source in (c, asm):
        subprocess.run(['clang','--target=aarch64-none-elf','-ffreestanding',
                        '-fno-builtin','-fno-stack-protector','-O2','-I',str(src),
                        '-c',str(source),'-o',str(source)+'.o'],check=True)
    objects=[str(asm)+'.o',str(c)+'.o']
    elf=a.output_dir/'gate.elf'
    raw=a.output_dir/'gate.bin'
    subprocess.run(['ld.lld','-e','gate','-T',str(link),*objects,'-o',str(elf)],check=True)
    subprocess.run(['ld.lld','-T',str(link),*objects,'--oformat=binary','-o',str(raw)],check=True)
    # ELF64 symbol table avoids relying on a host-specific cross nm executable.
    e=elf.read_bytes(); shoff=struct.unpack_from('<Q',e,40)[0]
    shnum=struct.unpack_from('<H',e,60)[0]
    sections=[struct.unpack_from('<IIQQQQIIQQ',e,shoff+i*64) for i in range(shnum)]
    symbols={}
    for s in sections:
        if s[1]!=2: continue
        strings=sections[s[6]]; names=e[strings[4]:strings[4]+strings[5]]
        for at in range(s[4],s[4]+s[5],s[9]):
            name,info,other,idx,value,size=struct.unpack_from('<IBBHQQ',e,at)
            key=names[name:].split(b'\0',1)[0].decode()
            if key: symbols[key]=value
    b=bytearray(original); changes=[]
    def change(at,data,reason):
        changes.append(dict(rva=hex(at),before=b[at:at+len(data)].hex(),
                            after=data.hex(),reason=reason))
        b[at:at+len(data)]=data
    def branch(at,target,reason):
        assert (target-at)%4==0 and -(1<<27)<=target-at<(1<<27)
        change(at,struct.pack('<I',0x14000000|(((target-at)//4)&0x3ffffff)),reason)
    def status(at,value,reason):
        # MOVZ X0 low16; MOVK X0 high16; RET. EFI status values below.
        change(at,struct.pack('<III',0xd2800000|((value&65535)<<5),
                0xf2e00000|(((value>>48)&65535)<<5),0xd65f03c0),reason)
    branch(0x105bc,symbols['gate'],'Pre-submit request policy')
    branch(0x11314,symbols['reserve_sync'],'Reject async before allocation')
    branch(0x41cc,symbols['install_lun'],'Publish only read-only synchronous BlockIo and device path')
    change(0x3f48,struct.pack('<I',0xaa1f03e3),'Global handle: terminate before private protocols')
    branch(0x4228,symbols['init_tail'],'Skip WP notification, RPMB open/protocol, GPT/RPMB listeners and async events')
    status(0x15a4,0x8000000000000008,'BlockIo WriteBlocks: EFI_WRITE_PROTECTED before allocation')
    status(0x331c,0x8000000000000008,'Common writes: EFI_WRITE_PROTECTED')
    status(0x5198,0x8000000000000008,'Erase: EFI_WRITE_PROTECTED')
    status(0x9d90,0x8000000000000003,'Secure storsec route: EFI_UNSUPPORTED')
    status(0x48b8,0x8000000000000003,'Boot-LUN setter: EFI_UNSUPPORTED')
    change(0x39ec,struct.pack('<I',0xd65f03c0),'Disable listener notification callback')
    change(0xc224,struct.pack('<II',0x12800000,0xd65f03c0),'Optional WriteBooster: unsupported (-1)')
    # Exact pinned layout has room for one more section header; no old RVA moves.
    pe=struct.unpack_from('<I',b,0x3c)[0]; opt=pe+24
    count=struct.unpack_from('<H',b,pe+6)[0]
    optsize=struct.unpack_from('<H',b,pe+20)[0]
    header=opt+optsize+count*40
    assert count==3 and header==0xfd8 and len(b)==BASE
    assert not any(b[header:header+40])
    payload=raw.read_bytes(); padded=(len(payload)+4095)&~4095
    b.extend(payload+bytes(padded-len(payload)))
    struct.pack_into('<8sIIIIIIHHI',b,header,b'.pad2ro\0',len(payload),BASE,
                     padded,BASE,0,0,0,0,0x60000020)
    struct.pack_into('<H',b,pe+6,count+1)
    struct.pack_into('<I',b,opt+4,struct.unpack_from('<I',b,opt+4)[0]+padded)
    struct.pack_into('<I',b,opt+56,BASE+padded)
    struct.pack_into('<I',b,opt+64,0) # checksum deliberately unset
    out=a.output_dir/'UFSDxe.discovery-only.efi'; out.write_bytes(b)
    report=dict(inputSHA256=PIN,outputSHA256=hashlib.sha256(b).hexdigest(),
                symbols=symbols,changes=changes,sectionBytes=len(payload),
                compiler=subprocess.check_output(['clang','--version'],text=True).splitlines()[0],
                linker=subprocess.check_output(['ld.lld','--version'],text=True).strip(),
                policySHA256=hashlib.sha256((src/'Pad2UfsReadPolicy.h').read_bytes()).hexdigest(),
                builderSHA256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                scope='Offline only; synchronous read discovery. Not DMA isolation or hardware qualification.')
    (a.output_dir/'manifest.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(dict(output=str(out),sha256=report['outputSHA256'],sectionBytes=len(payload))))


if __name__=='__main__': main()

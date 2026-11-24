#!/usr/bin/env python3
"""Append narrowly scoped streaming-DMA map/unmap to exact native PCI image."""
import argparse,hashlib,json,struct,subprocess
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--input',type=Path,required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args();old=a.input.read_bytes();pin='93ab53024f26a49ee73e4541a687986e1117a257bab30f62791404e41753af89';assert hashlib.sha256(old).hexdigest()==pin
out=a.output;out.mkdir(parents=True,exist_ok=False);here=Path(__file__).resolve().parent;start=len(old);assert start==0xa000
link=out/'dma.ld';link.write_text('''SECTIONS {
 . = 0xa000; .text : { *(.text*) *(.rodata*) }
 .data : { *(.data*) *(.bss*) . = ALIGN(8); BYTE(0); }
 /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
 native_allocate = 0x1e5c; native_free = 0x1eb4;
 native_map = 0x1e1c; native_unmap = 0x1e54;
}
''');obj=out/'dma.o';elf=out/'dma.elf';raw=out/'dma.bin'
subprocess.run(['clang','--target=aarch64-none-elf','-ffreestanding','-fno-builtin','-fno-stack-protector','-fno-pic','-O2','-Wall','-Wextra','-Werror','-I',str(here),'-c',str(here/'usb-dma-shim.c'),'-o',str(obj)],check=True)
subprocess.run(['ld.lld','-e','usb_dma_map','-T',str(link),str(obj),'-o',str(elf)],check=True);subprocess.run(['ld.lld','-T',str(link),str(obj),'--oformat=binary','-o',str(raw)],check=True)
e=elf.read_bytes();sections=[struct.unpack_from('<IIQQQQIIQQ',e,struct.unpack_from('<Q',e,40)[0]+i*64) for i in range(struct.unpack_from('<H',e,60)[0])];symbols={}
for s in sections:
 if s[1]!=2:continue
 st=sections[s[6]];names=e[st[4]:st[4]+st[5]]
 for at in range(s[4],s[4]+s[5],s[9]):
  n,info,other,idx,value,size=struct.unpack_from('<IBBHQQ',e,at);key=names[n:names.find(b'\0',n)].decode()
  if key:symbols[key]=value
end=max(s[3]+s[5] for s in sections if s[2]&2);padded=(end-start+4095)&~4095;payload=raw.read_bytes();assert len(payload)<=padded
b=bytearray(old);pe=struct.unpack_from('<I',b,60)[0];opt=pe+24;count=struct.unpack_from('<H',b,pe+6)[0];assert count==3
header=opt+struct.unpack_from('<H',b,pe+20)[0]+count*40;assert header+40<=struct.unpack_from('<I',b,opt+60)[0] and b[header:header+40]==bytes(40)
patches=[]
for offset,name,before in [(0x8170,'usb_dma_map',0x1e1c),(0x8178,'usb_dma_unmap',0x1e54)]:
 assert struct.unpack_from('<Q',b,offset)[0]==before;struct.pack_into('<Q',b,offset,symbols[name]);patches.append({'rva':hex(offset),'before':hex(before),'after':hex(symbols[name])})
# Both native method-pointer locations already have DIR64 relocations. Keep
# those entries; the PE loader relocates the replacement RVAs normally.
rva,n=struct.unpack_from('<II',b,opt+112+5*8);at=rva;fixups=set()
while at<rva+n:
 page,size=struct.unpack_from('<II',b,at);assert size>=8
 for off in range(at+8,at+size,2):
  entry=struct.unpack_from('<H',b,off)[0]
  if entry>>12==10:fixups.add(page+(entry&4095))
 at+=size
assert {0x8170,0x8178}<=fixups
struct.pack_into('<8sIIIIIIHHI',b,header,b'.pad2dm\0',padded,start,padded,start,0,0,0,0,0xe0000020);struct.pack_into('<H',b,pe+6,count+1)
b.extend(payload+bytes(padded-len(payload)));struct.pack_into('<I',b,opt+56,len(b));struct.pack_into('<I',b,opt+4,struct.unpack_from('<I',b,opt+4)[0]+padded);struct.pack_into('<I',b,opt+64,0)
allowed=set()
for at,n in [(header,40),(pe+6,2),(opt+56,4),(opt+4,4),(opt+64,4),(0x8170,16)]:allowed.update(range(at,at+n))
assert all(x==y or i in allowed for i,(x,y) in enumerate(zip(old,b)))
file=out/'XhciPciEmulationDxe.dma-bounce.efi';file.write_bytes(b)
m={'status':'OFFLINE ONLY: streaming DMA bounce fix; hardware qualification pending','inputSHA256':pin,'outputSHA256':hashlib.sha256(b).hexdigest(),'imageBytes':len(b),'symbols':symbols,'patches':patches,'originalCommonBufferMapPreserved':True,'originalAllocatorAndFreePreserved':True,'originalHardwareMethodsUnchanged':True,'sourceSHA256':{n:hashlib.sha256((here/n).read_bytes()).hexdigest() for n in ['Pad2UsbDma.h','usb-dma-shim.c']}}
(out/'manifest.json').write_text(json.dumps(m,indent=2)+'\n');print(json.dumps(m,indent=2))

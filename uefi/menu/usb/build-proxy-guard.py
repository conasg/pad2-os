#!/usr/bin/env python3
"""Observe and cancel only this USB boot's native ADSP proxy callbacks."""
import argparse,hashlib,json,struct,subprocess
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--input',type=Path,required=True);p.add_argument('--output-dir',type=Path,required=True);a=p.parse_args();b=bytearray(a.input.read_bytes());pin='a603e3d48cbcd709b8ae91b9a1b3c739ec73c208fc419ad45927a91a3357c63e';assert hashlib.sha256(b).hexdigest()==pin
out=a.output_dir;out.mkdir(parents=True,exist_ok=False);src=Path(__file__).resolve().parent;assert len(b)==0xa000
asm=out/'trampoline.S';asm.write_text('.text\n.global original_timer\noriginal_timer:\n stp x29,x30,[sp,#-32]!\n b timer_resume\n.global original_ssr\noriginal_ssr:\n stp x29,x30,[sp,#-32]!\n b ssr_resume\n')
link=out/'proxy.ld';link.write_text('''SECTIONS {
 . = 0xa000; .text : { *(.text*) *(.rodata*) }
 .data : { *(.data*) *(.bss*) . = ALIGN(8); BYTE(0); }
 /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
 proxy_bs = 0x86b0; proxy_configs = 0x82b0;
 native_timer = 0x14e4; timer_resume = 0x14e8; ssr_resume = 0x153c;
}
''');objs=[]
for source in (asm,src/'usb-proxy-guard.c'):
 obj=out/(source.name+'.o');objs.append(str(obj));subprocess.run(['clang','--target=aarch64-none-elf','-ffreestanding','-fno-builtin','-fno-stack-protector','-fno-pic','-Wall','-Wextra','-Werror','-O2','-c',str(source),'-o',str(obj)],check=True)
elf=out/'proxy.elf';raw=out/'proxy.bin';subprocess.run(['ld.lld','-e','usb_proxy_arm','-T',str(link),*objs,'-o',str(elf)],check=True);subprocess.run(['ld.lld','-T',str(link),*objs,'--oformat=binary','-o',str(raw)],check=True)
e=elf.read_bytes();sections=[struct.unpack_from('<IIQQQQIIQQ',e,struct.unpack_from('<Q',e,40)[0]+i*64) for i in range(struct.unpack_from('<H',e,60)[0])];symbols={}
for s in sections:
 if s[1]!=2:continue
 st=sections[s[6]];names=e[st[4]:st[4]+st[5]]
 for at in range(s[4],s[4]+s[5],s[9]):
  n,info,other,idx,value,size=struct.unpack_from('<IBBHQQ',e,at);name=names[n:names.find(b'\0',n)].decode()
  if name:symbols[name]=value
changes=[]
for at,target,expected,linkcall in [(0x14e4,'usb_proxy_timer','fd7bbea9',False),(0x1538,'usb_proxy_ssr','fd7bbea9',False),(0x1798,'usb_proxy_create_event','00013fd6',True),(0x17c4,'usb_proxy_set_timer','c0023fd6',True)]:
 assert b[at:at+4].hex()==expected;delta=symbols[target]-at;assert delta%4==0 and abs(delta)<1<<27
 after=struct.pack('<I',(0x94000000 if linkcall else 0x14000000)|((delta//4)&0x3ffffff));b[at:at+4]=after;changes.append({'rva':hex(at),'before':expected,'after':after.hex(),'target':target})
pe=struct.unpack_from('<I',b,60)[0];opt=pe+24;n=struct.unpack_from('<H',b,pe+6)[0];header=opt+struct.unpack_from('<H',b,pe+20)[0]+n*40;assert n==3 and header==0xfd8 and not any(b[header:header+40])
payload=raw.read_bytes();end=max(s[3]+s[5] for s in sections if s[2]&2);padded=(end-0xa000+4095)&~4095;assert len(payload)<=padded;b.extend(payload+bytes(padded-len(payload)))
struct.pack_into('<8sIIIIIIHHI',b,header,b'.pad2usb',padded,0xa000,padded,0xa000,0,0,0,0,0xe0000060);struct.pack_into('<H',b,pe+6,4);struct.pack_into('<I',b,opt+56,len(b));struct.pack_into('<I',b,opt+4,struct.unpack_from('<I',b,opt+4)[0]+padded);struct.pack_into('<I',b,opt+64,0)
old=a.input.read_bytes();assert b[0x1858:0x1898]==old[0x1858:0x1898]
(out/'PILProxyDxe.usb-guard.efi').write_bytes(b);report={'status':'OFFLINE ONLY; owned ADSP delayed-callback guard, hardware unqualified','inputSHA256':pin,'outputSHA256':hashlib.sha256(b).hexdigest(),'symbols':symbols,'changes':changes,'publicProxyEventMethodUnchanged':True,'imageBytes':len(b)};(out/'manifest.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))

#!/usr/bin/env python3
"""Offline RAM-test-only notification adapter for one pinned PmicGlinkDxe."""
import argparse,hashlib,json,struct,subprocess
from pathlib import Path
PIN='5b398538d48b9db4465b7b4d8198a6e16a47d46040aef5a034eed249c84c4bd2'
p=argparse.ArgumentParser();p.add_argument('--binary',type=Path,required=True);p.add_argument('--output-dir',type=Path,required=True);a=p.parse_args()
b=bytearray(a.binary.read_bytes());assert hashlib.sha256(b).hexdigest()==PIN
out=a.output_dir;out.mkdir(parents=True,exist_ok=False);src=Path(__file__).resolve().parent
asm=out/'trampoline.S';asm.write_text('.text\n.global original_rx\noriginal_rx:\n sub sp,sp,#0x50\n b rx_resume\n')
link=out/'gate.ld';link.write_text('''SECTIONS {
 . = 0xd000; .text : { *(.text*) *(.rodata*) }
 .data : { *(.data*) *(.bss*) . = ALIGN(8); BYTE(0); }
 /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
 rx_resume = 0x26b4; native_rx_done = 0x2080;
 link_up = 0xb270; channel_up = 0xb271; tx_done = 0xb272;
 transport = 0xb260; channel = 0xb268; boot_services = 0xb6e8;
}
''')
objects=[]
for source in (asm,src/'notification-gate.c'):
 obj=out/(source.name+'.o');objects.append(str(obj))
 subprocess.run(['clang','--target=aarch64-none-elf','-ffreestanding','-fno-builtin','-fno-stack-protector','-fno-pic','-O2','-I',str(src),'-c',str(source),'-o',str(obj)],check=True)
elf=out/'gate.elf';raw=out/'gate.bin'
subprocess.run(['ld.lld','-e','shutdown_notify','-T',str(link),*objects,'-o',str(elf)],check=True)
subprocess.run(['ld.lld','-T',str(link),*objects,'--oformat=binary','-o',str(raw)],check=True)
e=elf.read_bytes();shoff=struct.unpack_from('<Q',e,40)[0];shnum=struct.unpack_from('<H',e,60)[0];sections=[struct.unpack_from('<IIQQQQIIQQ',e,shoff+i*64) for i in range(shnum)];symbols={}
for s in sections:
 if s[1]!=2:continue
 st=sections[s[6]];names=e[st[4]:st[4]+st[5]]
 for at in range(s[4],s[4]+s[5],s[9]):
  name,info,other,idx,value,size=struct.unpack_from('<IBBHQQ',e,at);key=names[name:].split(b'\0',1)[0].decode()
  if key:symbols[key]=value
changes=[]
for at,target in ((0x4430,'shutdown_notify'),(0x26b0,'observe_rx')):
 before=bytes(b[at:at+4]);assert before==bytes.fromhex('ffc300d1' if at==0x4430 else 'ff4301d1')
 delta=symbols[target]-at;assert delta%4==0 and -(1<<27)<=delta<(1<<27)
 after=struct.pack('<I',0x14000000|((delta//4)&0x3ffffff));b[at:at+4]=after;changes.append({'rva':hex(at),'before':before.hex(),'after':after.hex(),'target':target})
pe=struct.unpack_from('<I',b,60)[0];opt=pe+24;n=struct.unpack_from('<H',b,pe+6)[0];header=opt+struct.unpack_from('<H',b,pe+20)[0]+n*40
assert n==3 and header==0xfd8 and len(b)==0xd000 and not any(b[header:header+40])
payload=raw.read_bytes();allocated_end=max(s[3]+s[5] for s in sections if s[2]&2);padded=(allocated_end-0xd000+4095)&~4095;assert len(payload)<=padded;b.extend(payload+bytes(padded-len(payload)))
struct.pack_into('<8sIIIIIIHHI',b,header,b'.pad2sd\0',padded,0xd000,padded,0xd000,0,0,0,0,0xe0000060)
struct.pack_into('<H',b,pe+6,n+1);struct.pack_into('<I',b,opt+56,len(b));struct.pack_into('<I',b,opt+4,struct.unpack_from('<I',b,opt+4)[0]+padded);struct.pack_into('<I',b,opt+64,0)
file=out/'PmicGlinkDxe.shutdown-test.efi';file.write_bytes(b)
report={'inputSHA256':PIN,'outputSHA256':hashlib.sha256(b).hexdigest(),'symbols':symbols,'changes':changes,'status':'OFFLINE ONLY; hardware delivery unverified; no installation','payloadBytes':len(payload),
        'sourceSHA256':{name:hashlib.sha256((src/name).read_bytes()).hexdigest() for name in ('build-notification-driver.py','notification-gate.c','Pad2ShutdownDelivery.h','Pad2ShutdownSubmit.h')}}
(out/'manifest.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))

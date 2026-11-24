#!/usr/bin/env python3
"""RAM-only observer at the original SCM SMC instruction, no secure-call changes."""
import argparse,hashlib,json,struct,subprocess
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--input',type=Path,required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args();old=a.input.read_bytes();pin='17080673bd72743fb1fb5b31531ba907ab1d6a7aa6ce0689e04f2c26a44459e0';assert hashlib.sha256(old).hexdigest()==pin
out=a.output;out.mkdir(parents=True,exist_ok=False);here=Path(__file__).resolve().parent;start=len(old);assert start==0xd000
link=out/'scm.ld';link.write_text('''SECTIONS {
 . = 0xd000; .text : { *(.text*) *(.rodata*) }
 .data : { *(.data*) *(.bss*) . = ALIGN(8); BYTE(0); }
 /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
 native_smc_return = 0x6fd0;
}
''');objs=[]
for name in ['scm-stop-observer.c','scm-stop-observer.S']:
 obj=out/(name+'.o');objs.append(str(obj));subprocess.run(['clang','--target=aarch64-none-elf','-mgeneral-regs-only','-ffreestanding','-fno-builtin','-fno-stack-protector','-fno-pic','-O2','-Wall','-Wextra','-Werror','-c',str(here/name),'-o',str(obj)],check=True)
elf=out/'scm.elf';raw=out/'scm.bin';subprocess.run(['ld.lld','-e','scm_stop_observer_arm','-T',str(link),*objs,'-o',str(elf)],check=True);subprocess.run(['ld.lld','-T',str(link),*objs,'--oformat=binary','-o',str(raw)],check=True)
e=elf.read_bytes();sections=[struct.unpack_from('<IIQQQQIIQQ',e,struct.unpack_from('<Q',e,40)[0]+i*64) for i in range(struct.unpack_from('<H',e,60)[0])];symbols={}
for s in sections:
 if s[1]!=2:continue
 st=sections[s[6]];names=e[st[4]:st[4]+st[5]]
 for at in range(s[4],s[4]+s[5],s[9]):
  n,info,other,idx,value,size=struct.unpack_from('<IBBHQQ',e,at);key=names[n:names.find(b'\0',n)].decode()
  if key:
   assert idx or key=='native_smc_return',key
   symbols[key]=value
end=max(s[3]+s[5] for s in sections if s[2]&2);padded=(end-start+4095)&~4095;payload=raw.read_bytes();assert len(payload)<=padded
b=bytearray(old);pe=struct.unpack_from('<I',b,60)[0];opt=pe+24;count=struct.unpack_from('<H',b,pe+6)[0];assert count==3
header=opt+struct.unpack_from('<H',b,pe+20)[0]+count*40;assert header+40<=struct.unpack_from('<I',b,opt+60)[0] and b[header:header+40]==bytes(40)
assert b[0x6fcc:0x6fd0]==bytes.fromhex('030000d4');delta=symbols['scm_stop_observer_smc']-0x6fcc;assert delta%4==0 and abs(delta)<1<<27;struct.pack_into('<I',b,0x6fcc,0x14000000|((delta//4)&0x3ffffff))
struct.pack_into('<8sIIIIIIHHI',b,header,b'.pad2sc\0',padded,start,padded,start,0,0,0,0,0xe0000060);struct.pack_into('<H',b,pe+6,count+1);b.extend(payload+bytes(padded-len(payload)));struct.pack_into('<I',b,opt+56,len(b));struct.pack_into('<I',b,opt+4,struct.unpack_from('<I',b,opt+4)[0]+padded);struct.pack_into('<I',b,opt+64,0)
allowed=set()
for at,n in [(header,40),(pe+6,2),(opt+56,4),(opt+4,4),(opt+64,4),(0x6fcc,4)]:allowed.update(range(at,at+n))
assert all(x==y or i in allowed for i,(x,y) in enumerate(zip(old,b)))
assert b[0x2410:0x24c0]==old[0x2410:0x24c0] and b[0x6fd0:0x6ffc]==old[0x6fd0:0x6ffc]
file=out/'ScmDxeCompat.stop-observer.efi';file.write_bytes(b)
m={'status':'OFFLINE ONLY: passive RAM SMC observer; no firmware/SMC bypass','inputSHA256':pin,'outputSHA256':hashlib.sha256(b).hexdigest(),'imageBytes':len(b),'symbols':symbols,'patch':{'rva':0x6fcc,'before':'030000d4','after':b[0x6fcc:0x6fd0].hex()},'nativePublicWrapperAndContinuationUnchanged':True,'sourceSHA256':{n:hashlib.sha256((here/n).read_bytes()).hexdigest() for n in ['scm-stop-observer.c','scm-stop-observer.S']}}
(out/'manifest.json').write_text(json.dumps(m,indent=2)+'\n');print(json.dumps(m,indent=2))

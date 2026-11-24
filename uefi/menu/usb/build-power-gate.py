#!/usr/bin/env python3
"""Append private USB-property gate; preserve public PMIC ABI and prior guards."""
import argparse,hashlib,json,struct,subprocess
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--input',type=Path,required=True);p.add_argument('--output-dir',type=Path,required=True);a=p.parse_args()
b=bytearray(a.input.read_bytes());pin=hashlib.sha256(b).hexdigest()
inputs={
 '68aad4be7def5879218086cb0894a27cedeafacbeb45f644ae7ece9fb446a79f':53708,
 '37bdfb27552f0b99f9ecc2f18a548b0c4cbd298feedeb743caa4d74b71c5683a':53916,
 'd9af21a026e17cb558d20ecad758021b5f1ef6bc189cc4c0dd0c87f48af2a5f1':54964,
}
assert pin in inputs, 'unqualified channel/notification input'
out=a.output_dir;out.mkdir(parents=True,exist_ok=False);src=Path(__file__).resolve().parent;start=len(b);assert start==0xe000
old_rx=inputs[pin]
assert struct.unpack_from('<I',b,0x26b0)[0]==0x14000000|(((old_rx-0x26b0)//4)&0x3ffffff)
link=out/'power.ld';link.write_text('''SECTIONS {
 . = 0xe000; .text : { *(.text*) *(.rodata*) }
 .data : { *(.data*) *(.bss*) . = ALIGN(8); BYTE(0); }
 /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
 previous_rx = 53708; native_rx_done = 0x2080;
 link_up = 0xb270; channel_up = 0xb271; tx_done = 0xb272;
 transport = 0xb260; channel = 0xb268; boot_services = 0xb6e8;
}
'''.replace('previous_rx = 53708;',f'previous_rx = {old_rx};'))
obj=out/'power.o';elf=out/'power.elf';raw=out/'power.bin'
subprocess.run(['clang','--target=aarch64-none-elf','-Wall','-Wextra','-Werror','-ffreestanding','-fno-builtin','-fno-stack-protector','-fno-pic','-O2','-I',str(src),'-c',str(src/'usb-power-gate.c'),'-o',str(obj)],check=True)
# No base relocations are added for the append: reject any absolute address.
o=obj.read_bytes();shoff=struct.unpack_from('<Q',o,40)[0]
for i in range(struct.unpack_from('<H',o,60)[0]):
 sh=struct.unpack_from('<IIQQQQIIQQ',o,shoff+i*64)
 if sh[1]==4:
  for at in range(sh[4],sh[4]+sh[5],24):assert struct.unpack_from('<Q',o,at+8)[0]&0xffffffff not in (257,258),'appended gate needs a base relocation'
subprocess.run(['ld.lld','-e','usb_power_request','-T',str(link),str(obj),'-o',str(elf)],check=True)
subprocess.run(['ld.lld','-T',str(link),str(obj),'--oformat=binary','-o',str(raw)],check=True)
e=elf.read_bytes();sections=[struct.unpack_from('<IIQQQQIIQQ',e,struct.unpack_from('<Q',e,40)[0]+i*64) for i in range(struct.unpack_from('<H',e,60)[0])];symbols={}
for s in sections:
 if s[1]!=2:continue
 st=sections[s[6]];names=e[st[4]:st[4]+st[5]]
 for at in range(s[4],s[4]+s[5],s[9]):
  n,info,other,idx,value,size=struct.unpack_from('<IBBHQQ',e,at);key=names[n:names.find(b'\0',n)].decode()
  if key:symbols[key]=value
allocated_end=max(s[3]+s[5] for s in sections if s[2]&2);padded=(allocated_end-start+4095)&~4095;payload=raw.read_bytes();assert len(payload)<=padded
pe=struct.unpack_from('<I',b,60)[0];opt=pe+24;assert struct.unpack_from('<H',b,pe+6)[0]==4
header=opt+struct.unpack_from('<H',b,pe+20)[0]+3*40
name,vs,rva,rs,offset=struct.unpack_from('<8sIIII',b,header);assert name==b'.pad2sd\0' and vs==rs==4096 and rva==offset==0xd000
before=bytes(b[0x26b0:0x26b4]);delta=symbols['usb_power_rx']-0x26b0;assert delta%4==0 and abs(delta)<1<<27
b[0x26b0:0x26b4]=struct.pack('<I',0x14000000|((delta//4)&0x3ffffff))
b.extend(payload+bytes(padded-len(payload)));struct.pack_into('<I',b,header+8,vs+padded);struct.pack_into('<I',b,header+16,rs+padded)
struct.pack_into('<I',b,opt+56,len(b));struct.pack_into('<I',b,opt+4,struct.unpack_from('<I',b,opt+4)[0]+padded);struct.pack_into('<I',b,opt+64,0)
# Every byte outside the RX branch, PE size/checksum fields and append must match.
old=a.input.read_bytes();allowed=set(range(0x26b0,0x26b4))
for at,n in ((header+8,4),(header+16,4),(opt+56,4),(opt+4,4),(opt+64,4)):allowed.update(range(at,at+n))
assert all(x==y or i in allowed for i,(x,y) in enumerate(zip(old,b)))
file=out/'PmicGlinkDxe.usb-power.efi';file.write_bytes(b)
report={'status':'OFFLINE ONLY: private property transport; board authorization and firmware cleanup adapter not integrated','inputSHA256':pin,'outputSHA256':hashlib.sha256(b).hexdigest(),'symbols':symbols,'publicShutdownEntryUnchanged':b[0x4430:0x4434]==old[0x4430:0x4434],'patch':{'rva':'0x26b0','before':before.hex(),'after':bytes(b[0x26b0:0x26b4]).hex()},'payloadBytes':len(payload),'imageBytes':len(b)}
if pin!='68aad4be7def5879218086cb0894a27cedeafacbeb45f644ae7ece9fb446a79f':
 inherited=json.loads(a.input.with_name('manifest.json').read_text())
 assert inherited['outputSHA256']==pin and inherited['symbols']['observe_rx']==old_rx
 report['shutdownSymbols']={name:inherited['symbols'][name] for name in ('shutdown_notify','shutdown_diagnostics','state')}
 if 'shutdown_submit_diagnostics' in inherited['symbols']:
  report['shutdownSymbols']['shutdown_submit_diagnostics']=inherited['symbols']['shutdown_submit_diagnostics']
 report['notificationInputSHA256']=inherited['notificationInputSHA256']
report['sourceSHA256']={name:hashlib.sha256((src/name).read_bytes()).hexdigest() for name in ('build-power-gate.py','usb-power-gate.c','Pad2UsbPowerProtocol.h','../shutdown/Pad2ShutdownSubmit.h')}
(out/'manifest.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))

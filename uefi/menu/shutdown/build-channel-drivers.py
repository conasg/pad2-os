#!/usr/bin/env python3
"""Offline-only components. Not yet approved for hardware or installed builds."""
import argparse,hashlib,json,struct,subprocess
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--glink',type=Path,required=True);p.add_argument('--notification-dir',type=Path,required=True);p.add_argument('--output-dir',type=Path,required=True);a=p.parse_args()
out=a.output_dir;out.mkdir(parents=True,exist_ok=False)
b=bytearray(a.glink.read_bytes());assert hashlib.sha256(b).hexdigest()=='f8f9778affcfbadf0fcd7e279eda5e949064e73e0bc88b55ec10ffb5eab5cb72'
link=out/'channel.ld';link.write_text('''SECTIONS {
 . = 0xf000; .text : { *(.text*) *(.rodata*) }
 .data : { *(.data*) *(.bss*) . = ALIGN(8); BYTE(0); }
 /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
 gl_contexts = 0xd5c0;
 gl_smem_protocol = 0xd5d0;
 native_register = 0x1564; native_link_poll = 0x183c;
 native_fifo_poll = 0x6078;
 native_open = 0x15d4; native_channel_poll = 0x1874;
 gl_bs = 0xd3a8; gl_config = 0xd5e0; gl_config_count = 0xd5e8;
 gl_protocol = 0xd0c8; gl_protocol_guid = 0xd068;
 gl_core_init = 0x3bc8; gl_smem_init = 0x69c4; gl_native_config = 0x6fa4;
}
''')
src=Path(__file__).with_name('glink-shutdown-entry.c');obj=out/'channel.o';elf=out/'channel.elf';raw=out/'channel.bin'
subprocess.run(['clang','--target=aarch64-none-elf','-ffreestanding','-fno-builtin','-fno-stack-protector','-fno-pic','-O2','-c',str(src),'-o',str(obj)],check=True)
subprocess.run(['ld.lld','-e','gl_shutdown_entry','-T',str(link),str(obj),'-o',str(elf)],check=True)
subprocess.run(['ld.lld','-T',str(link),str(obj),'--oformat=binary','-o',str(raw)],check=True)
e=elf.read_bytes();shoff=struct.unpack_from('<Q',e,40)[0];shnum=struct.unpack_from('<H',e,60)[0];ss=[struct.unpack_from('<IIQQQQIIQQ',e,shoff+i*64) for i in range(shnum)];symbols={}
for s in ss:
 if s[1]!=2:continue
 t=ss[s[6]];names=e[t[4]:t[4]+t[5]]
 for at in range(s[4],s[4]+s[5],s[9]):
  name,info,other,idx,value,size=struct.unpack_from('<IBBHQQ',e,at);key=names[name:].split(b'\0',1)[0].decode()
  if key:symbols[key]=value
changes=[]
for at,target,expected,opcode in [(0x1438,'gl_shutdown_entry','ff0301d1',0x14000000),(0x6a44,'gl_lpass_config','58010094',0x94000000),(0x603c,'gl_observe_receive_lookup','00013fd6',0x94000000)]:
 assert b[at:at+4].hex()==expected
 delta=symbols[target]-at;assert delta%4==0 and -(1<<27)<=delta<(1<<27)
 v=struct.pack('<I',opcode|((delta//4)&0x3ffffff));b[at:at+4]=v;changes.append({'rva':hex(at),'before':expected,'after':v.hex()})
# Existing ABS64 relocation entries for these table slots remain valid.
for slot,target,old in [(1,'gl_observe_register',0x1564),(3,'gl_observe_open',0x15d4),(15,'gl_observe_link_poll',0x183c),(16,'gl_observe_channel_poll',0x1874)]:
 at=0xd0c8+slot*8
 assert struct.unpack_from('<Q',b,at)[0]==old
 before=b[at:at+8].hex();struct.pack_into('<Q',b,at,symbols[target])
 changes.append({'rva':hex(at),'before':before,'after':b[at:at+8].hex(),'purpose':'observe native channel operation'})
pe=struct.unpack_from('<I',b,60)[0];opt=pe+24;n=struct.unpack_from('<H',b,pe+6)[0];header=opt+struct.unpack_from('<H',b,pe+20)[0]+n*40
assert len(b)==0xf000 and n==3 and header==0xfd8 and not any(b[header:header+40])
payload=raw.read_bytes();end=max(s[3]+s[5] for s in ss if s[2]&2);size=(end-0xf000+4095)&~4095
b.extend(payload+bytes(size-len(payload)));struct.pack_into('<8sIIIIIIHHI',b,header,b'.pad2gl\0',size,0xf000,size,0xf000,0,0,0,0,0xe0000060)
struct.pack_into('<H',b,pe+6,n+1);struct.pack_into('<I',b,opt+56,len(b));struct.pack_into('<I',b,opt+4,struct.unpack_from('<I',b,opt+4)[0]+size);struct.pack_into('<I',b,opt+64,0)
(out/'GLinkDxe.shutdown-only.efi').write_bytes(b)
m=json.loads((a.notification_dir/'manifest.json').read_text());pmic=bytearray((a.notification_dir/'PmicGlinkDxe.shutdown-test.efi').read_bytes());assert hashlib.sha256(pmic).hexdigest()=='6b7db3208834fe5ab4dba1bce520fa84879775f45f83826f8deddc8aa07e60ed'
# Restore the native intended 1000-poll budget by widening its byte counters.
# Both stack fields have four bytes before the next variable. Keep frame size,
# ABI, increment and original compare999 intact; never extend by wrapping.
for at,expected in [(0x22c4,0x390023e8),(0x2344,0x394023e8),(0x23c0,0x394023e8),(0x23c8,0x390023e8),(0x23d8,0x394023e2)]:
 word=struct.unpack_from('<I',pmic,at)[0];assert word==expected
 # Unsigned immediate offsets are scaled by access size: offset8 becomes imm2.
 struct.pack_into('<I',pmic,at,(word&~(4095<<10))|(2<<10)|(1<<31))
for at,expected in [(0x2460,0x381e83a8),(0x25a0,0x385e83a8),(0x262c,0x385e83a8),(0x2634,0x381e83a8)]:
 word=struct.unpack_from('<I',pmic,at)[0];assert word==expected
 # Unscaled signed offsets remain byte offsets for a 32-bit access.
 struct.pack_into('<I',pmic,at,word|(1<<31))
# Timeout must fail even if a stale readiness bit became set during errors.
# Retarget the existing conditional deadline branches to their error blocks.
for at,old,new in [(0x234c,0x23f8,0x2410),(0x25a8,0x263c,0x2654)]:
 word=struct.unpack_from('<I',pmic,at)[0]
 assert (word&0xff000010)==0x54000000 and at+(((word>>5)&0x7ffff)*4)==old
 struct.pack_into('<I',pmic,at,(word&~(0x7ffff<<5))|(((new-at)//4)<<5))
(out/'PmicGlinkDxe.shutdown-test.efi').write_bytes(pmic)
original=(a.notification_dir/'PmicGlinkDxe.shutdown-test.efi').read_bytes()
for at in (0x22c4,0x2344,0x23c0,0x23c8,0x23d8,0x2460,0x25a0,0x262c,0x2634,0x234c,0x25a8):
 m['changes'].append({'rva':hex(at),'before':original[at:at+4].hex(),'after':pmic[at:at+4].hex(),'purpose':'finite channel initialization; timeout must fail'})
m.update(outputSHA256=hashlib.sha256(pmic).hexdigest(),channelInitBounds={'linkPolls':1000,'openPolls':1000,'notHardwareQualified':True})
(out/'manifest.json').write_text(json.dumps(m,indent=2)+'\n')
report={'status':'OFFLINE COMPONENTS ONLY; no firmware integration or hardware qualification','glinkSHA256':hashlib.sha256(b).hexdigest(),'pmicSHA256':m['outputSHA256'],'symbols':symbols,'changes':changes,'limits':['Targeted SMEM/IPC review completed; native callback timing still hardware-dependent','Only outer PMIC waits bounded; transport callbacks not proven bounded','No OS handoff after deferred channel initialization']}
(out/'channel-report.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))

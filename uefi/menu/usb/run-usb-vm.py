#!/usr/bin/env python3
"""Real generic USB stack, FAT fallback, image launch/return on isolated QEMU disks."""
import argparse,importlib.util,json,hashlib,shutil,subprocess,struct
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--dma-bounce',action='store_true');p.add_argument('--require-trace',action='store_true');p.add_argument('--headers',type=Path,required=True);p.add_argument('--assets-header',type=Path,required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args();out=a.output.resolve();out.mkdir(parents=True,exist_ok=False)
here=Path(__file__).resolve().parent;fixturepath=here.parent/'storage/efi-probe/run-probe.py';sp=importlib.util.spec_from_file_location('fat',fixturepath);fat=importlib.util.module_from_spec(sp);sp.loader.exec_module(fat)
compiler=['clang','--target=aarch64-pc-windows-msvc','-ffreestanding','-fshort-wchar','-fno-stack-protector','-fno-builtin','-O2','-Wall','-Wextra','-Werror','-Wno-unused-function','-Wno-unused-const-variable','-Wno-pragma-pack','-I',str(a.headers),'-I',str(a.headers/'AArch64'),'-I',str(a.assets_header.parent)]
if a.require_trace:compiler+=['-DREQUIRE_TRACE=1']
if a.dma_bounce:compiler+=['-DDMA_BOUNCE=1']
subprocess.run(compiler+['-c',str(here/'UsbReturnTest.c'),'-o',str(out/'child.obj')],check=True)
subprocess.run(['lld-link','/entry:EfiMain','/subsystem:efi_application','/nodefaultlib','/machine:arm64','/out:'+str(out/'CHILD.EFI'),str(out/'child.obj')],check=True)
subprocess.run(compiler+['-c',str(here/'UsbExitTest.c'),'-o',str(out/'exit-child.obj')],check=True)
subprocess.run(['lld-link','/entry:EfiMain','/subsystem:efi_application','/nodefaultlib','/machine:arm64','/out:'+str(out/'EXIT-CHILD.EFI'),str(out/'exit-child.obj')],check=True)
child=(out/'CHILD.EFI').read_bytes();results=[]
for mode,label in [(0,'valid'),(1,'no-drive'),(2,'missing'),(3,'wrong-arch'),(4,'exit-handoff')]:
 d=out/label;d.mkdir();subprocess.run(compiler+['-DSCENARIO='+str(mode),'-c',str(here/'vm-usb-suite.c'),'-o',str(d/'main.obj')],check=True)
 subprocess.run(compiler+['-c',str(here.parent/'storage/efi-probe/runtime.c'),'-o',str(d/'runtime.obj')],check=True)
 subprocess.run(['lld-link','/entry:EfiMain','/subsystem:efi_application','/nodefaultlib','/machine:arm64','/out:'+str(d/'BOOTAA64.EFI'),str(d/'main.obj'),str(d/'runtime.obj')],check=True)
 boot,_=fat.fat_disk({'EFI/BOOT/BOOTAA64.EFI':(d/'BOOTAA64.EFI').read_bytes()});(d/'internal.img').write_bytes(boot)
 media=(out/'EXIT-CHILD.EFI').read_bytes() if mode==4 else child
 if mode==3:
  media=bytearray(media);pe=struct.unpack_from('<I',media,60)[0];struct.pack_into('<H',media,pe+4,0x8664);media=bytes(media)
 removable,_=fat.fat_disk({} if mode==2 else {'EFI/BOOT/BOOTAA64.EFI':media});(d/'usb.img').write_bytes(removable)
 shutil.copyfile('/opt/homebrew/share/qemu/edk2-arm-vars.fd',d/'vars.fd')
 cmd=['qemu-system-aarch64','-machine','virt,accel=tcg','-cpu','cortex-a72','-m','512','-nographic','-monitor','none','-nic','none','-semihosting-config','enable=on,target=native','-drive','if=pflash,format=raw,readonly=on,file=/opt/homebrew/share/qemu/edk2-aarch64-code.fd','-drive',f'if=pflash,format=raw,file={d}/vars.fd','-drive',f'if=none,format=raw,readonly=on,file={d}/internal.img,id=internal','-device','virtio-blk-device,drive=internal','-device','qemu-xhci,id=xhci']
 if mode!=1:cmd+=['-drive',f'if=none,format=raw,readonly=on,file={d}/usb.img,id=usb','-device','usb-storage,bus=xhci.0,drive=usb']
 with (d/'boot.log').open('wb') as f:subprocess.run(cmd,stdout=f,stderr=subprocess.STDOUT,timeout=100,check=True)
 log=(d/'boot.log').read_text(errors='replace');assert ('PAD2 EXIT BOOT SERVICES RETRY PASS' in log if mode==4 else 'PAD2 USB VM SUITE PASS' in log) and 'PAD2 USB VM SUITE FAIL' not in log,log[-5000:]
 assert 'PAD2 PASSIVE PORT SNAPSHOT PASS' in log
 if a.dma_bounce:assert 'PAD2 STREAMING DMA ENUMERATION PASS' in log
 if a.dma_bounce and mode not in (1,2):assert 'PAD2 STREAMING DMA CLEANUP PASS' in log
 if a.require_trace:assert 'PAD2 DRIVER TRACE SNAPSHOT PASS' in log
 if mode==0:assert 'USB EFI APPLICATION STARTED' in log and 'PAD2 USB CHILD RETURNED' in log
 if mode==4:assert 'PAD2 FIRST EXIT REQUESTED FRESH MAP' in log
 if mode==3:assert 'USB EFI APPLICATION STARTED' not in log and 'PAD2 WRONG ARCHITECTURE REJECTED' in log
 assert (d/'usb.img').read_bytes()==removable and (d/'internal.img').read_bytes()==boot
 results.append({'scenario':label,'status':'PASS','mediaUnchanged':True});print(label,'PASS',flush=True)
(out/'result.json').write_text(json.dumps({'status':'PASS','scope':__doc__,'cases':results,'limits':'Qualcomm native host adapter and tablet electrical behavior are separate hardware qualification.'},indent=2)+'\n')

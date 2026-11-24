#!/usr/bin/env python3
"""Read-only 4K-sector GPT/FAT discovery using real QEMU EFI protocols."""
import argparse,hashlib,importlib.util,json,shutil,subprocess,uuid
from pathlib import Path
def module(name,path):
    s=importlib.util.spec_from_file_location(name,path);m=importlib.util.module_from_spec(s);s.loader.exec_module(m);return m
p=argparse.ArgumentParser();p.add_argument('--headers',type=Path,required=True);p.add_argument('--output-dir',type=Path,required=True)
p.add_argument("--driver-header",type=Path)
p.add_argument('--file-probe',choices=['success','missing','modified'])
a=p.parse_args();out=a.output_dir.resolve();out.mkdir(parents=True,exist_ok=False)
here=Path(__file__).resolve().parent;fixture=module('probe_fixture',here/'run-probe.py');gpt=module('gpt_fixture',here.parent/'test-gpt.py')
extra=['-DPAD2_TEST_DEFERRED=1','-I',str(a.driver_header.resolve().parent)] if a.driver_header else []
child=None
if a.file_probe:
    subprocess.run(['clang','--target=aarch64-pc-windows-msvc','-ffreestanding','-fshort-wchar',
      '-fno-stack-protector','-fno-builtin','-O2','-Wall','-Wextra','-Werror',
      '-I',str(a.headers.resolve()),'-I',str(a.headers.resolve()/'AArch64'),
      '-c',str(here/'file-child.c'),'-o',str(out/'file-child.obj')],check=True)
    subprocess.run(['lld-link','/subsystem:efi_application','/entry:EfiMain','/nodefaultlib',
      '/machine:arm64','/timestamp:0','/out:'+str(out/'PROBE.EFI'),str(out/'file-child.obj')],check=True)
    child=(out/'PROBE.EFI').read_bytes()
    (out/'Pad2FileProbeImage.h').write_text('STATIC CONST UINT8 Pad2FileProbeImage[]={'+','.join(str(b) for b in child)+'};\n')
    extra+=['-DPAD2_FILE_EXECUTION_PROBE=1','-I',str(out)]
    gpt.PART=uuid.UUID('13583fae-a3f9-57f3-a971-76d7154ed8f5').bytes_le
for source in ['standard','runtime']:
    subprocess.run(['clang','--target=aarch64-pc-windows-msvc','-ffreestanding','-fshort-wchar',
      '-fno-stack-protector','-fno-builtin','-O2','-Wall','-Wextra','-Werror',
      '-I',str(a.headers.resolve()),'-I',str(a.headers.resolve()/'AArch64'),
      *extra,'-c',str(here/(source+'.c')),'-o',str(out/(source+'.obj'))],check=True)
subprocess.run(['lld-link','/subsystem:efi_application','/entry:EfiMain','/nodefaultlib','/machine:arm64',
  '/out:'+str(out/'BOOTAA64.EFI'),str(out/'standard.obj'),str(out/'runtime.obj')],check=True)
files={'EFI/BOOT/BOOTAA64.EFI':(out/'BOOTAA64.EFI').read_bytes()}
if child and a.file_probe!='missing':
    files['EFI/PAD2/PROBE.EFI']=child if a.file_probe=='success' else child+b'changed'
volume,_=fixture.fat_disk(files)
original,_=gpt.gpt_disk(volume,4096,256);disk=out/'readonly-4k.img';disk.write_bytes(original)
variables=out/'variables.fd';shutil.copyfile('/opt/homebrew/share/qemu/edk2-arm-vars.fd',variables)
cmd=['qemu-system-aarch64','-machine','virt,accel=tcg','-cpu','cortex-a72','-m','512','-nographic','-monitor','none','-nic','none',
 '-drive','if=pflash,format=raw,readonly=on,file=/opt/homebrew/share/qemu/edk2-aarch64-code.fd',
 '-drive',f'if=pflash,format=raw,file={variables}',
 '-drive',f'if=none,format=raw,readonly=on,file={disk},id=probe',
 '-device','virtio-blk-device,drive=probe,logical_block_size=4096,physical_block_size=4096']
with (out/'boot.log').open('wb') as f:subprocess.run(cmd,stdout=f,stderr=subprocess.STDOUT,timeout=90,check=True)
log=(out/'boot.log').read_text(errors='replace')
markers=['GPT valid; 1 partitions; 1 ESPs','EDK2: 1 partitions; 1/1 ESPs','FAT ESPs: 1; fallback MZ headers: 1']
negative=a.file_probe in ('missing','modified')
markers+=['PAD2 FAIL: EFI file load/start/return'] if negative else ['PAD2 STANDARD VM PASS']
if a.file_probe=='success':markers+=['EFI application ran from the ESP.','EFI FILE LOAD / START / RETURN PASSED']
for marker in markers:
    assert marker in log,log[-4000:]
assert ('PAD2 FAIL:' in log)==negative and disk.read_bytes()==original
if negative:assert 'EFI application ran from the ESP.' not in log
r={'result':'PASS','physicalBlockBytes':4096,'partitions':1,'esp':1,'fatEsp':1,'fallbackFileReadOnly':True,
   'diskUnchanged':True,'exactDeferredDriversStarted':bool(a.driver_header),'applicationSHA256':hashlib.sha256((out/'BOOTAA64.EFI').read_bytes()).hexdigest(),
   'limits':'VM already has resident disk drivers; optional exact tablet modules LoadImage/StartImage is tested, but binding ownership and Qualcomm hardware are not. No OS handoff or persistence writes.'}
if a.file_probe:
    r.update(fileProbeScenario=a.file_probe,childExecuted=not negative,childSHA256=hashlib.sha256(child).hexdigest(),
      expectedFailure=negative,filesystem='FAT16 fixture on 4K logical disk; tablet FAT32 is separate hardware qualification')
(out/'result.json').write_text(json.dumps(r,indent=2)+'\n');print(json.dumps(r,indent=2))

#!/usr/bin/env python3
"""Test proposed GPT plus empty 4K FAT32 ESP with real EFI protocols in QEMU.
The sparse disk is a metadata-only simulation: Android/Linux contents are holes.
It must NEVER be flashed. A separate read-only 512-byte disk boots the test app.
"""
import argparse,hashlib,importlib.util,json,shutil,subprocess
from pathlib import Path

def module(name,path):
 s=importlib.util.spec_from_file_location(name,path);m=importlib.util.module_from_spec(s);s.loader.exec_module(m);return m
p=argparse.ArgumentParser();p.add_argument('--rehearsal',type=Path,required=True);p.add_argument('--headers',type=Path,required=True);p.add_argument('--driver-header',type=Path,required=True);a=p.parse_args()
root=a.rehearsal.resolve();out=root/'vm-proposed-esp';out.mkdir(exist_ok=False)
here=Path(__file__).resolve().parent.parent/'storage/efi-probe'
fixture=module('fixture',here/'run-probe.py')
for name in ['standard','runtime']:
 subprocess.run(['clang','--target=aarch64-pc-windows-msvc','-ffreestanding','-fshort-wchar','-fno-stack-protector','-fno-builtin','-O2','-Wall','-Wextra','-Werror','-DPAD2_VM_BOOTDISK=1','-DPAD2_TEST_DEFERRED=1','-I',str(a.headers.resolve()),'-I',str(a.headers.resolve()/'AArch64'),'-I',str(a.driver_header.resolve().parent),'-c',str(here/(name+'.c')),'-o',str(out/(name+'.obj'))],check=True)
subprocess.run(['lld-link','/subsystem:efi_application','/entry:EfiMain','/nodefaultlib','/machine:arm64','/out:'+str(out/'BOOTAA64.EFI'),str(out/'standard.obj'),str(out/'runtime.obj')],check=True)
boot,_=fixture.fat_disk({'EFI/BOOT/BOOTAA64.EFI':(out/'BOOTAA64.EFI').read_bytes()});(out/'runner.img').write_bytes(boot)
plan=json.loads((root/'proposed-gpt/plan.json').read_text());primary=(root/'proposed-gpt/primary.proposed.img').read_bytes();backup=(root/'proposed-gpt/backup.proposed.img').read_bytes();fat=(root/'esp-empty.fat32.img').read_bytes()
disk=out/'NEVER-FLASH-metadata-only-simulation.img'
with disk.open('xb') as f:
 f.truncate(251108786176);f.seek(0);f.write(primary);f.seek(61305851*4096);f.write(backup);f.seek(plan['espFirstLba']*4096);f.write(fat)
variables=out/'variables.fd';shutil.copyfile('/opt/homebrew/share/qemu/edk2-arm-vars.fd',variables)
cmd=['qemu-system-aarch64','-machine','virt,accel=tcg','-cpu','cortex-a72','-m','512','-nographic','-monitor','none','-nic','none','-drive','if=pflash,format=raw,readonly=on,file=/opt/homebrew/share/qemu/edk2-aarch64-code.fd','-drive',f'if=pflash,format=raw,file={variables}','-drive',f'if=none,format=raw,readonly=on,file={out/"runner.img"},id=runner','-device','virtio-blk-device,drive=runner','-drive',f'if=none,format=raw,readonly=on,file={disk},id=target','-device','virtio-blk-device,drive=target,logical_block_size=4096,physical_block_size=4096']
with (out/'boot.log').open('wb') as f:subprocess.run(cmd,stdout=f,stderr=subprocess.STDOUT,timeout=90,check=True)
log=(out/'boot.log').read_text(errors='replace')
for marker in ['GPT valid; 16 partitions; 1 ESPs','EDK2: 16 partitions; 1/1 ESPs','FAT ESPs: 1; fallback MZ headers: 0','PAD2 STANDARD VM PASS']:assert marker in log,log[-4000:]
assert 'PAD2 FAIL:' not in log
with disk.open('rb') as f:
 assert f.read(len(primary))==primary;f.seek(61305851*4096);assert f.read(len(backup))==backup;f.seek(plan['espFirstLba']*4096);assert f.read(len(fat))==fat
r={'result':'PASS','partitions':16,'esp':1,'fatEsp':1,'fatSectorBytes':4096,'fallbackFile':'absent as expected','gptAndFatBytesUnchanged':True,'diskAttachedReadOnly':True,'limits':'QEMU resident drivers; exact deferred tablet drivers start but binding ownership not proven. Metadata-only sparse disk omits OS data; never flash. No tablet changes.'}
(out/'result.json').write_text(json.dumps(r,indent=2)+'\n');print(json.dumps(r,indent=2))

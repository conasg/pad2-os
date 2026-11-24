#!/usr/bin/env python3
"""Build/run an isolated ARM64 EFI integration probe twice on a disposable FAT16 disk.

Uses local clang/lld/QEMU and copied pinned EDK2 headers. Network disabled; no
host/device disk is opened. Outputs must be new. This is not a tablet test.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import zlib
import importlib.util

_spec=importlib.util.spec_from_file_location("gpt_fixture",Path(__file__).resolve().parent.parent/"test-gpt.py")
_gpt=importlib.util.module_from_spec(_spec);_spec.loader.exec_module(_gpt)

SECTOR=512; SECTORS=32768; FAT_SECTORS=128; ROOT_SECTORS=32
DATA_SECTOR=1+2*FAT_SECTORS+ROOT_SECTORS


def fat_disk(files):
    disk=bytearray(SECTORS*SECTOR)
    disk[:3]=b'\xeb\x3c\x90'; disk[3:11]=b'PAD2TEST'
    struct.pack_into('<HBHBHHBHHHII',disk,11,512,1,1,2,512,SECTORS,0xf8,FAT_SECTORS,63,255,0,0)
    disk[36]=0x80; disk[38]=0x29
    struct.pack_into('<I',disk,39,0x50414432)
    disk[43:54]=b'PAD2 TEST  '; disk[54:62]=b'FAT16   '; disk[510:512]=b'\x55\xaa'
    fat=bytearray(FAT_SECTORS*SECTOR); struct.pack_into('<HH',fat,0,0xfff8,0xffff)
    cursor=2; allocations={}
    def allocate(name,data):
        nonlocal cursor
        count=max(1,(len(data)+511)//512); first=cursor
        for i in range(count):
            struct.pack_into('<H',fat,(cursor+i)*2,0xffff if i==count-1 else cursor+i+1)
        offset=(DATA_SECTOR+cursor-2)*512
        disk[offset:offset+len(data)]=data
        allocations[name]={'cluster':first,'offset':offset,'bytes':len(data),'clusters':count}
        cursor+=count; return first
    def entry(name,cluster,size,directory=False):
        e=bytearray(32); e[:11]=name; e[11]=0x10 if directory else 0x20
        struct.pack_into('<H',e,26,cluster); struct.pack_into('<I',e,28,size); return e
    efi=allocate('EFI',bytes(512)); boot=allocate('EFI/BOOT',bytes(512)); pad=allocate('EFI/PAD2',bytes(512))
    root=(1+2*FAT_SECTORS)*512
    disk[root:root+32]=entry(b'EFI        ',efi,0,True)
    ed=allocations['EFI']['offset']
    for i,e in enumerate([entry(b'.          ',efi,0,True),entry(b'..         ',0,0,True),entry(b'BOOT       ',boot,0,True),entry(b'PAD2       ',pad,0,True)]):
        disk[ed+i*32:ed+(i+1)*32]=e
    slots={'EFI/BOOT':2,'EFI/PAD2':2}
    for directory,cluster in [('EFI/BOOT',boot),('EFI/PAD2',pad)]:
        at=allocations[directory]['offset']
        disk[at:at+32]=entry(b'.          ',cluster,0,True)
        disk[at+32:at+64]=entry(b'..         ',efi,0,True)
    for path,data in files.items():
        parent,name=path.rsplit('/',1); stem,ext=name.split('.')
        assert len(stem)<=8 and len(ext)<=3
        cluster=allocate(path,data)
        at=allocations[parent]['offset']+slots[parent]*32; slots[parent]+=1
        disk[at:at+32]=entry((stem.ljust(8)+ext.ljust(3)).encode(),cluster,len(data))
    for i in range(2): disk[(1+i*FAT_SECTORS)*512:(1+(i+1)*FAT_SECTORS)*512]=fat
    return bytes(disk),allocations


def tlv(kind,number,data):
    return struct.pack('<HHI',kind,number,len(data))+data+bytes((-len(data))%4)


def registration(failure):
    def option(filename,bad_partition=False):
        name=('\\EFI\\PAD2\\'+filename).encode('utf-16le')+b'\0\0'
        hd=struct.pack('<BBHIQQ16sBB',4,1,42,1,2048,SECTORS,bytes(16) if bad_partition else _gpt.PART,2,2)
        path=hd+struct.pack('<BBH',4,4,len(name)+4)+name+b'\x7f\xff\x04\0'
        return struct.pack('<IH',1,len(path))+'Offline EFI probe'.encode('utf-16le')+b'\0\0'+path+struct.pack('<I',0x12345678)
    return (tlv(1,0,b'\x08\0\x07\0')+tlv(2,0,b'\x08\0')+tlv(3,0,b'\x05\0')+
            tlv(4,8,option('FAIL.EFI' if failure=='start' else 'MISSING.EFI',failure=='resolution'))+tlv(4,7,option('HELLO.EFI')))


def validate_slot(data):
    if data[:8]!=b'PAD2BST1': return None
    version,length,generation,pcrc,hcrc=struct.unpack_from('<IIQII',data,8)
    assert version==1 and length<=61408 and generation
    payload=data[32:32+length]
    assert zlib.crc32(data[:28])==hcrc and zlib.crc32(payload)==pcrc
    footer=data[61440:]
    assert footer[:8]==b'PD2DONE1'
    assert struct.unpack_from('<QII',footer,8)==(generation,hcrc,pcrc)
    assert zlib.crc32(footer[:24])==struct.unpack_from('<I',footer,24)[0]
    assert not any(data[32+length:61440]) and not any(footer[28:])
    kinds=[]; at=0
    while at<len(payload):
        kind,number,size=struct.unpack_from('<HHI',payload,at); kinds.append(kind)
        at+=8+size+(-size)%4
    assert at==len(payload)
    return {'generation':generation,'hasBootNext':2 in kinds,'payloadSHA256':hashlib.sha256(payload).hexdigest()}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--headers',type=Path,required=True)
    parser.add_argument('--output-dir',type=Path,required=True)
    parser.add_argument('--scenario',choices=['normal','corrupt-backup','wrong-identity','duplicate-disk','readonly-store'],default='normal')
    parser.add_argument('--copied-driver',type=Path)
    parser.add_argument('--first-failure',choices=['missing','resolution','start'],default='missing')
    args=parser.parse_args(); out=args.output_dir.resolve()
    out.mkdir(parents=True,exist_ok=False)
    here=Path(__file__).resolve().parent
    compiler=shutil.which('clang'); linker=shutil.which('lld-link'); qemu=shutil.which('qemu-system-aarch64')
    assert compiler and linker and qemu
    common=[compiler,'--target=aarch64-pc-windows-msvc','-ffreestanding','-fshort-wchar',
            '-fno-stack-protector','-fno-builtin','-O2','-Wall','-Wextra','-Werror','-Wno-unused-function',
            '-I',str(args.headers.resolve()),'-I',str(args.headers.resolve()/'AArch64')]
    for source in ['main','child','failure','runtime']:
        subprocess.run(common+['-c',str(here/(source+'.c')),'-o',str(out/(source+'.obj'))],check=True)
    for target,source in [('BOOTAA64.EFI','main'),('HELLO.EFI','child'),('FAIL.EFI','failure')]:
        subprocess.run([linker,'/subsystem:efi_application','/entry:EfiMain','/nodefaultlib',
                        '/machine:arm64','/out:'+str(out/target),str(out/(source+'.obj')),str(out/'runtime.obj')],check=True)
    files={'EFI/BOOT/BOOTAA64.EFI':(out/'BOOTAA64.EFI').read_bytes(),
           'EFI/PAD2/HELLO.EFI':(out/'HELLO.EFI').read_bytes(),
           'EFI/PAD2/FAIL.EFI':(out/'FAIL.EFI').read_bytes(),
           'EFI/PAD2/IDENTITY.BIN':b'PAD2PROB','EFI/PAD2/REGISTER.BIN':registration(args.first_failure),
           'EFI/PAD2/STORE0.BIN':bytes(65536),'EFI/PAD2/STORE1.BIN':bytes(65536)}
    if args.copied_driver:files['EFI/PAD2/UFSDXE.EFI']=args.copied_driver.read_bytes()
    volume,allocations=fat_disk(files)
    original,partitionOffset=_gpt.gpt_disk(volume)
    for allocation in allocations.values():allocation['offset']+=partitionOffset
    if args.scenario=='corrupt-backup':
        changed=bytearray(original);changed[-512+16]^=1;original=bytes(changed)
    if args.scenario=='wrong-identity':
        changed=bytearray(original)
        for offset in (512,len(changed)-512):
            changed[offset+56]^=1;struct.pack_into('<I',changed,offset+16,0)
            struct.pack_into('<I',changed,offset+16,zlib.crc32(changed[offset:offset+92]))
        original=bytes(changed)
    disk=out/'probe-gpt.img'; disk.write_bytes(original)
    (out/'allocations.json').write_text(json.dumps(allocations,indent=2)+'\n')
    code=Path('/opt/homebrew/share/qemu/edk2-aarch64-code.fd')
    variables=out/'variables.fd'; shutil.copyfile('/opt/homebrew/share/qemu/edk2-arm-vars.fd',variables)
    command=[qemu,'-machine','virt,accel=tcg','-cpu','cortex-a72','-m','512',
             '-nographic','-monitor','none','-nic','none',
             '-drive',f'if=pflash,format=raw,readonly=on,file={code}',
             '-drive',f'if=pflash,format=raw,file={variables}',
             '-drive',f'if=none,format=raw,file={disk},id=probe',
             '-device','virtio-blk-device,drive=probe']
    if args.scenario=='duplicate-disk':
        clone=out/'clone.img';clone.write_bytes(original)
        command+=['-drive',f'if=none,format=raw,file={clone},id=clone',
                  '-device','virtio-blk-device,drive=clone']
    if args.scenario in ('readonly-store','corrupt-backup'):
        # The whole disposable disk is read-only: opening/committing the managed
        # store must fail before any BootNext-selected loader can execute.
        # Also prevent the stock PartitionDxe from auto-repairing the negative
        # GPT fixture before this application can validate it.
        command=[item+',readonly=on' if item.startswith('if=none,format=raw,file=') else item for item in command]
    for attempt in ((1,2) if args.scenario=='normal' else (1,)):
        with (out/f'boot-{attempt}.log').open('wb') as log:
            subprocess.run(command,stdout=log,stderr=subprocess.STDOUT,timeout=90,check=True)
        text=(out/f'boot-{attempt}.log').read_text(errors='replace')
        if args.scenario!='normal':
            assert 'PAD2 FAIL:' in text and 'PAD2 CHILD' not in text and 'PAD2 INITIAL COMMIT PASS' not in text,text[-4000:]
            assert disk.read_bytes()==original
            if args.scenario=='duplicate-disk':assert clone.read_bytes()==original
            report={'result':'PASS','scenario':args.scenario,'noDiskChanges':True,'noChildExecuted':True}
            (out/'result.json').write_text(json.dumps(report,indent=2)+'\n')
            print(json.dumps(report));return
        required=['PAD2 GPT IDENTITY PASS','PAD2 FAILED ENTRY FALLBACK PASS','PAD2 CHILD BOOTCURRENT PASS','PAD2 CHILD OPTIONS PASS','PAD2 EFI LOAD/START/RETURN PASS','PAD2 OFFLINE EFI PROBE PASS']
        required+=[{'missing':'PAD2 LOAD FAILED; NEXT ENTRY','resolution':'PAD2 ENTRY RESOLUTION FAILED; NEXT ENTRY','start':'PAD2 START FAILED; NEXT ENTRY'}[args.first_failure]]
        if args.first_failure=='start':required+=['PAD2 INTENTIONAL CHILD FAILURE']
        required+=['PAD2 INITIAL COMMIT PASS','PAD2 BOOTNEXT DURABLY CONSUMED'] if attempt==1 else ['PAD2 RESTART PERSISTENCE PASS']
        if args.copied_driver:required+=['PAD2 COPIED DRIVER LOAD/UNLOAD PASS; NOT STARTED']
        assert all(marker in text for marker in required),text[-4000:]
        assert 'PAD2 FAIL:' not in text
        print(f'PASS: isolated EFI boot {attempt}',flush=True)
    final=disk.read_bytes(); records=[]
    for i in (0,1):
        a=allocations[f'EFI/PAD2/STORE{i}.BIN']; data=final[a['offset']:a['offset']+a['bytes']]
        (out/f'store-{i}.bin').write_bytes(data); records.append(validate_slot(data))
    latest=max((r for r in records if r),key=lambda r:r['generation'])
    assert latest['generation']==2 and not latest['hasBootNext']
    for name,data in files.items():
        if '/STORE' in name: continue
        a=allocations[name]; assert final[a['offset']:a['offset']+a['bytes']]==data
    report={'result':'PASS: two isolated ARM64 UEFI boots; managed store persistence and standard EFI child execution',
            'records':records,'gptIdentityValidated':True,'failedEntryFallback':args.first_failure,'childOptionalDataPreserved':True,'bootNextConsumedBeforeLaunch':True,
            'firmwareSHA256':hashlib.sha256(code.read_bytes()).hexdigest(),
            'applicationSHA256':hashlib.sha256(files['EFI/BOOT/BOOTAA64.EFI']).hexdigest(),
            'qemu':subprocess.check_output([qemu,'--version'],text=True).splitlines()[0],
            'changedSectors':sum(original[i:i+512]!=final[i:i+512] for i in range(0,len(final),512)),
            'scope':'VM GPT/ESP FAT file backend only. No tablet, UFS, runtime variable backend or physical power-loss qualification.'}
    (out/'result.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))


if __name__=='__main__': main()

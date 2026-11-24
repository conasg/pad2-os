#!/usr/bin/env python3
"""Apply V3 changes only inside the isolated, pinned v22 builder clone."""
from pathlib import Path
import shutil

def replace(path, old, new):
    text=path.read_text()
    if text.count(old)!=1: raise RuntimeError(f'unexpected source: {path}: {old}')
    path.write_text(text.replace(old,new))

def main():
    lib=Path('Silicon/Silicium/SiliciumPkg/Library/BootManagerLib')
    source=Path('/storage')
    for name in ['Pad2LinuxManifest.h','Pad2ReadBoundedFile.h','Pad2ExternalLinuxFiles.h']:
        shutil.copy2(source/name,lib/name)
    for dest in [lib/'Pad2Payload.h',Path('Silicon/Silicium/SiliciumPkg/Sec/Pad2Payload.h')]:
        shutil.copy2(source/'Pad2Payload.h',dest)
    p=lib/'Pad2RamBoot.c'
    replace(p,'#include "Pad2LinuxFiles.h"','#include "Pad2ExternalLinuxFiles.h"')
    replace(p,'*(CHAR16 *)(mPad2Base+mPad2Header->CommandOffset+mPad2Header->CommandSize-2)!=0',
        'mPad2Header->Magic[7]!=\'3\'')
    replace(p,'Pad2PrepareLinuxFiles(Esp,&Dtb,&Command,KernelBytes,CommandBytes);',
        'Pad2PrepareExternalLinuxFiles(Esp,&Dtb,&Command,&KernelBytes,&CommandBytes);')
    replace(p,'Kernel=mPad2Base+mPad2Header->KernelOffset; KernelBytes=(UINTN)mPad2Header->KernelSize;\n'
        '    Dtb=mPad2Base+mPad2Header->DtbOffset; Command=(CHAR16 *)(mPad2Base+mPad2Header->CommandOffset);\n'
        '    CommandBytes=(UINTN)mPad2Header->CommandSize;\n'
        '    mPad2InitrdData=mPad2Base+mPad2Header->InitrdOffset; mPad2InitrdBytes=(UINTN)mPad2Header->InitrdSize;',
        'Kernel=NULL; KernelBytes=0; Dtb=NULL; Command=NULL; CommandBytes=0;\n'
        '    mPad2InitrdData=NULL; mPad2InitrdBytes=0;')
    inf=lib/'BootManagerLib.inf'
    replace(inf,'[Packages]','[Packages]\n  CryptoPkg/CryptoPkg.dec')
    replace(inf,'[LibraryClasses]','[LibraryClasses]\n  BaseCryptLib')
    # The normal disabled-SecureBoot mapping is a NULL crypto library. Override
    # only BDS, without changing platform authentication policy or other drivers.
    dsc=Path('Silicon/Silicium/SiliciumPkg/SiliciumPkg.dsc.inc')
    replace(dsc,'MdeModulePkg/Universal/BdsDxe/BdsDxe.inf {\n    <LibraryClasses>',
        'MdeModulePkg/Universal/BdsDxe/BdsDxe.inf {\n    <LibraryClasses>\n'
        '      BaseCryptLib|OpensslPkg/Library/BaseCryptLib/BaseCryptLib.inf\n'
        '      OpensslLib|OpensslPkg/Library/OpensslLib/OpensslLib.inf\n'
        # SHA256 has no entropy dependency. Keep unsupported random operations
        # failing closed; do not add RNG protocol dispatch to the boot path.
        '      RngLib|MdePkg/Library/BaseRngLibNull/BaseRngLibNull.inf\n'
        '      IntrinsicLib|CryptoPkg/Library/IntrinsicLib/IntrinsicLib.inf')
    shutil.copy2(p,'/out/built-Pad2RamBoot.c')

if __name__=='__main__': main()

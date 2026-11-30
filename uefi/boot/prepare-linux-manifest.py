#!/usr/bin/env python3
"""Create a bounded Linux payload manifest offline; never changes a device.

This supports future firmware without embedded Linux reference bytes. It is
not an authentication/signature scheme or a generic EFI boot-entry format.
"""
import argparse,hashlib,json,struct,zlib
from pathlib import Path

NAMES=('Image.efi','pad2.dtb','initrd.gz','cmdline.utf16')
LIMITS=((64,134217728),(40,2097152),(1,134217728),(2,8192))
def encode(folder):
    data=bytearray(struct.pack('<8sIII8x',b'PD2LNX01',1,4,192));report={}
    for name,(low,high) in zip(NAMES,LIMITS):
        path=folder/name
        size=path.stat().st_size
        if path.is_symlink() or not path.is_file() or not low<=size<=high:raise ValueError(name+' invalid size or file type')
        contents=path.read_bytes()
        if len(contents)!=size:raise ValueError('File changed while reading: '+name)
        if name=='Image.efi' and (contents[:2]!=b'MZ' or contents[56:60]!=b'ARM\x64'):raise ValueError('Expected ARM64 EFI kernel')
        if name=='pad2.dtb' and (contents[:4]!=bytes.fromhex('d00dfeed') or struct.unpack_from('>I',contents,4)[0]!=size):raise ValueError('DTB extent')
        if name=='initrd.gz' and contents[:2]!=b'\x1f\x8b':raise ValueError('Expected gzip initramfs')
        if name=='cmdline.utf16':
            if size%2:raise ValueError('Odd command size')
            command=contents.decode('utf-16le')
            if not command.endswith('\0') or '\0' in command[:-1]:raise ValueError('Command terminator')
        digest=hashlib.sha256(contents).digest()
        data+=struct.pack('<Q',size)+digest
        report[name]={'bytes':size,'sha256':digest.hex()}
    assert len(data)==188
    data+=struct.pack('<I',zlib.crc32(data));return bytes(data),report
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--files',type=Path,required=True);p.add_argument('--output-dir',type=Path,required=True);a=p.parse_args()
    data,report=encode(a.files);a.output_dir.mkdir(parents=True,exist_ok=False)
    (a.output_dir/'LINUX.BIN').write_bytes(data)
    (a.output_dir/'manifest.json').write_text(json.dumps({'format':'PD2LNX01','files':report,'status':'offline only; not consumed by current firmware'},indent=2)+'\n')
    print('Prepared 192-byte Linux manifest; no device changes')
if __name__=='__main__':main()

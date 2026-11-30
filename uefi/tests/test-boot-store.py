#!/usr/bin/env python3
"""Independent fixture encoder and sanitizer runner for the C store/parser.

Only writes to a newly created output directory. Never opens a disk/device.
The simulated power-cut model preserves the other slot and honors flush barriers;
it is not evidence that a particular FAT/controller/backend satisfies that model.
"""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import uuid
import zlib

SLOT, BODY = 65536, 61440


def option(description='Linux', attrs=1, optional=b'root=PARTUUID=test\0'):
    guid=uuid.UUID('00112233-4455-6677-8899-aabbccddeeff')
    hd=struct.pack('<BBHIQQ16sBB',4,1,42,9,2048,131072,guid.bytes_le,2,2)
    name='\\EFI\\Linux\\BOOTAA64.EFI'.encode('utf-16le')+b'\0\0'
    path=hd+struct.pack('<BBH',4,4,len(name)+4)+name+b'\x7f\xff\x04\0'
    return struct.pack('<IH',attrs,len(path))+description.encode('utf-16le')+b'\0\0'+path+optional


def tlv(kind,number,data):
    return struct.pack('<HHI',kind,number,len(data))+data+bytes((-len(data))%4)


def registry(next_number=None, label='Linux', attrs=1):
    data=tlv(1,0,struct.pack('<HH',7,9))+tlv(3,0,struct.pack('<H',5))
    data+=tlv(4,7,option(label,attrs))+tlv(4,9,option('Recovery'))
    if next_number is not None:
        data+=tlv(2,0,struct.pack('<H',next_number))
    return data


def slot(payload,generation):
    assert len(payload)<=BODY-32
    pcrc=zlib.crc32(payload)
    header=struct.pack('<8sIIQI',b'PAD2BST1',1,len(payload),generation,pcrc)
    hcrc=zlib.crc32(header)
    header+=struct.pack('<I',hcrc)
    footer=struct.pack('<8sQII',b'PD2DONE1',generation,hcrc,pcrc)
    footer+=struct.pack('<I',zlib.crc32(footer))
    return header+payload+bytes(BODY-32-len(payload))+footer+bytes(SLOT-BODY-len(footer))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir',type=Path,required=True)
    args=parser.parse_args(); out=args.output_dir
    out.mkdir(parents=True,exist_ok=False)
    old=slot(registry(),3); new=slot(registry(9,label='Linux \U0001f427'),4)
    (out/'old.bin').write_bytes(old); (out/'new.bin').write_bytes(new)
    cases=[]
    def add(name,data,choice=0):
        assert len(data)==SLOT
        cases.append((name,data,choice))
    add('valid_new',new,1)
    add('same_generation_identical',old,0)
    add('same_generation_conflict',slot(registry(label='Different'),3),-2)
    add('older_generation',slot(registry(),2),0)
    add('zero_generation',slot(registry(),0),0)
    add('missing_bootorder',slot(tlv(4,7,option()),4))
    add('duplicate_order',slot(tlv(1,0,b'\x07\0\x07\0'),4))
    add('duplicate_next',slot(registry(9)+tlv(2,0,b'\x07\0'),4))
    add('duplicate_option',slot(registry()+tlv(4,7,option()),4))
    add('unknown_kind',slot(registry()+tlv(8,0,b''),4))
    add('bad_order_size',slot(tlv(1,0,b'\x07'),4))
    add('too_many_options',slot(tlv(1,0,b'')+b''.join(tlv(4,i,option()) for i in range(33)),4))
    # Missing targets are legal: selection skips unavailable entries.
    add('missing_order_and_next_targets',slot(tlv(1,0,b'\xff\xff')+tlv(2,0,b'\x04\0'),4),1)
    add('empty_registry_order',slot(tlv(1,0,b''),4),1)
    add('application_category_preserved',slot(registry(attrs=0x101),4),1)
    for index in [0,8,12,16,24,28,32,BODY-1,BODY,BODY+8,BODY+16,BODY+20,BODY+24,BODY+28,SLOT-1]:
        corrupt=bytearray(new); corrupt[index]^=0x80
        add(f'corrupt_{index}',bytes(corrupt))
    # Repair outer CRCs so malformed load options must be rejected by the parser.
    raw=option()
    for length in range(8):
        add(f'option_header_truncated_{length}',slot(tlv(1,0,b'')+tlv(4,7,raw[:length]),4))
    for index,value in [(4,0),(5,255),(6,0x00),(7,0xdc)]:
        bad=bytearray(raw); bad[index]=value
        # Isolated low surrogate must be constructed as a pair of bytes.
        if index==6: bad[6:8]=b'\0\xdc'
        if index==7: bad[6:8]=b'\0\xd8'; bad[8:10]=b'A\0'
        add(f'option_invalid_{index}',slot(tlv(1,0,b'')+tlv(4,7,bad),4))
    metadata=[]
    with (out/'cases.bin').open('wb') as f:
        for name,data,choice in cases:
            f.write(struct.pack('<i',choice)); f.write(data); metadata.append(name)
    (out/'cases.json').write_text(json.dumps(metadata,indent=2)+'\n')
    uefi=Path(__file__).resolve().parent.parent
    source=Path(__file__).resolve().parent/'test-boot-store.c'
    exe=out/'test-boot-store'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-g',
                    '-I',str(uefi/'src/storage'),
                    '-fsanitize=address,undefined',str(source),'-o',str(exe)],check=True)
    result=subprocess.run([str(exe),str(out)],check=True,capture_output=True,text=True)
    (out/'result.txt').write_text(result.stdout)
    print(result.stdout,end='')


if __name__=='__main__': main()

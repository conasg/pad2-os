#!/usr/bin/env python3
"""Create a new managed UEFI snapshot offline. Never modifies an existing store.

Input: JSON entries with number, label, kind (android/linux/efi). EFI entries
supply an ESP partition GUID, partition number/start/size (in blocks), path,
and optional UTF-16 command line. The list order is BootOrder. Output is staged
separately; this tool does not write devices or runtime firmware variables.
"""
import argparse, json, struct, uuid, zlib
from pathlib import Path
SLOT=65536
BODY=61440
PLATFORM=uuid.UUID('c9f97892-d25b-4e59-95a6-093b1fa90fc8')

def tlv(kind,number,data):
    return struct.pack('<HHI',kind,number,len(data))+data+bytes((-len(data))%4)

def text(s,limit):
    if not isinstance(s,str) or not s or '\0' in s or len(s)>limit:
        raise ValueError('invalid text')
    return s.encode('utf-16le')+b'\0\0'

def encode(config,generation):
    if not isinstance(config,dict) or set(config)-{'entries','timeout'}:raise ValueError('unsupported configuration field')
    if type(generation) is not int or not 1<=generation<2**64: raise ValueError('generation out of range')
    entries=config['entries'];timeout=config.get('timeout',5)
    if not isinstance(entries,list) or not 1<=len(entries)<=32: raise ValueError('entry count')
    if type(timeout) is not int or not 0<=timeout<=60: raise ValueError('timeout must be 0..60 seconds')
    order=[];records=[]
    for e in entries:
        allowed={'number','label','kind'}
        if e.get('kind')=='efi':allowed|={'partition','start','size','guid','path','command'}
        if set(e)-allowed:raise ValueError('unsupported entry field')
        n=e['number']
        if type(n) is not int or not 0<=n<=65535 or n in order: raise ValueError('entry number')
        order.append(n);label=text(e['label'],60);kind=e['kind'];optional=b''
        if kind in ('android','linux'):
            path=struct.pack('<BBH',4,3,21)+PLATFORM.bytes_le+bytes([0 if kind=='android' else 1])
        elif kind=='efi':
            part=e['partition'];start=e['start'];size=e['size']
            if any(type(v) is not int for v in [part,start,size]) or not 1<=part<=2**32-1 or not 0<=start<2**64 or not 1<=size<2**64-start: raise ValueError('partition geometry')
            name=e['path']
            if not name.startswith('\\') or '/' in name or any(x in ('.','..','') for x in name.split('\\')[1:]): raise ValueError('absolute EFI path required')
            name=text(name,240)
            path=struct.pack('<BBHIQQ16sBB',4,1,42,part,start,size,uuid.UUID(e['guid']).bytes_le,2,2)
            path+=struct.pack('<BBH',4,4,len(name)+4)+name
            if e.get('command'): optional=text(e['command'],4095)
        else: raise ValueError('unsupported entry kind')
        path+=b'\x7f\xff\x04\0'
        records.append(tlv(4,n,struct.pack('<IH',1,len(path))+label+path+optional))
    payload=tlv(1,0,struct.pack('<'+'H'*len(order),*order))+tlv(3,0,struct.pack('<H',timeout))+b''.join(records)
    if len(payload)>BODY-32:raise ValueError('snapshot too large')
    pc=zlib.crc32(payload);head=struct.pack('<8sIIQI',b'PAD2BST1',1,len(payload),generation,pc);hc=zlib.crc32(head)
    foot=struct.pack('<8sQII',b'PD2DONE1',generation,hc,pc);foot+=struct.pack('<I',zlib.crc32(foot))
    return head+struct.pack('<I',hc)+payload+bytes(BODY-32-len(payload))+foot+bytes(SLOT-BODY-len(foot))

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--config',type=Path,required=True);p.add_argument('--generation',type=int,required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args()
    blob=encode(json.loads(a.config.read_text()),a.generation)
    with a.output.open('xb') as f:f.write(blob)
if __name__=='__main__':main()

#!/usr/bin/env python3
"""Read-only ELF/SEFW inventory. Bounds checks are not signature authentication.

SEFW layout is described by Linux qcom-geni-se.c, pinned in the touch evidence.
No firmware is loaded, rewritten, selected for hardware, or extracted for boot.
"""
import argparse,hashlib,json,struct
from pathlib import Path

class InvalidImage(ValueError):pass

def span(data,offset,length,label):
    if offset<0 or length<0 or offset>len(data) or length>len(data)-offset:
        raise InvalidImage(label+' outside container')
    return data[offset:offset+length]

def inspect(data):
    h=span(data,0,52,'ELF header')
    if h[:7]!=b'\x7fELF\x01\x01\x01':raise InvalidImage('expected little-endian ELF32 version 1')
    kind,machine,version,entry,phoff,shoff,flags,ehsize,phsize,phnum,shsize,shnum,shstr=struct.unpack_from('<HHIIIIIHHHHHH',h,16)
    if (kind,machine,version,ehsize,phsize)!=(2,164,1,52,32):raise InvalidImage('unexpected QUP ELF format')
    if not 2<=phnum<=128 or phoff<52:raise InvalidImage('invalid program header table')
    span(data,phoff,phnum*phsize,'program headers')
    records=[]
    for i in range(phnum):
        typ,off,va,pa,size,memsize,pflags,align=struct.unpack_from('<8I',data,phoff+i*phsize)
        payload=span(data,off,size,f'segment {i}')
        if typ!=1:continue
        if memsize<size:raise InvalidImage('load segment smaller in memory than file')
        if align and align&(align-1):raise InvalidImage('non-power-of-two segment alignment')
        r={'segment':i,'offset':off,'length':size,'flags':pflags,'sha256':hashlib.sha256(payload).hexdigest()}
        if payload[:4]!=b'SEFW':r['kind']='other-load';records.append(r);continue
        hdr=span(payload,0,28,'SEFW header')
        magic,hversion,core,protocol,fwversion,cfgversion,words,fwoff,count,idxoff,valoff=struct.unpack('<III8H',hdr)
        if hversion!=1:raise InvalidImage('unsupported SEFW version')
        if not words or not count:raise InvalidImage('empty SEFW array')
        if fwoff<28 or idxoff<28 or valoff<28:raise InvalidImage('SEFW array overlaps header')
        if fwoff%4 or valoff%4:raise InvalidImage('unaligned SEFW word array')
        firmware=span(payload,fwoff,words*4,'firmware words')
        indices=span(payload,idxoff,count,'configuration indices')
        values=span(payload,valoff,count*4,'configuration values')
        ranges=sorted([(fwoff,fwoff+len(firmware)),(idxoff,idxoff+len(indices)),(valoff,valoff+len(values))])
        if any(a[1]>b[0] for a,b in zip(ranges,ranges[1:])):raise InvalidImage('overlapping SEFW arrays')
        r.update(kind='SEFW',header_version=hversion,core_version=core,protocol=protocol,
                 firmware_version=fwversion,configuration_version=cfgversion,
                 firmware_words=words,configuration_pairs=count,
                 firmware_sha256=hashlib.sha256(firmware).hexdigest(),
                 configuration_indices_sha256=hashlib.sha256(indices).hexdigest(),
                 configuration_values_sha256=hashlib.sha256(values).hexdigest())
        records.append(r)
    if not any(r['kind']=='SEFW' for r in records):raise InvalidImage('no SEFW records')
    return {'image_sha256':hashlib.sha256(data).hexdigest(),'image_bytes':len(data),
            'program_header_count':phnum,'records':records,
            'scope':'Offline container and array bounds only; not authentication, hardware compatibility or a load decision.'}

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('image',type=Path);a=p.parse_args()
    try:result=inspect(a.image.read_bytes())
    except (InvalidImage,OSError) as e:p.exit(1,str(e)+'\n')
    print(json.dumps(result,indent=2))
if __name__=='__main__':main()

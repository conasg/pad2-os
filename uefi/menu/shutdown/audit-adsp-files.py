#!/usr/bin/env python3
"""Read-only audit of saved FAT16 firmware and retained split ELF files.

No device access; this is identity/layout evidence, not signature validation.
"""
import argparse, hashlib, json, struct
from pathlib import Path
p=argparse.ArgumentParser()
p.add_argument('--modem',type=Path,required=True)
p.add_argument('--files',type=Path,required=True)
a=p.parse_args()
b=a.modem.read_bytes()
u16=lambda o:struct.unpack_from('<H',b,o)[0]
assert b[54:62]==b'FAT16   ' and b[510:512]==b'\x55\xaa'
sector=u16(11);spc=b[13];reserved=u16(14);nfats=b[16];roots=u16(17);spf=u16(22)
assert sector==4096 and spc==4 and nfats==2
fat=b[reserved*sector:(reserved+spf)*sector]
assert fat==b[(reserved+spf)*sector:(reserved+2*spf)*sector]
root=(reserved+nfats*spf)*sector
data=root+((roots*32+sector-1)//sector)*sector
def chain(c):
    seen=set();out=bytearray()
    while c<0xfff8:
        assert 2<=c<0xfff0 and c not in seen
        seen.add(c);start=data+(c-2)*spc*sector
        assert start+spc*sector<=len(b)
        out.extend(b[start:start+spc*sector])
        c=struct.unpack_from('<H',fat,c*2)[0]
    return bytes(out)
def entries(raw):
    result={}
    longname={}
    for off in range(0,len(raw),32):
        e=raw[off:off+32]
        if e[0]==0:break
        if e[0]==0xe5:
            longname={};continue
        if e[11]==15:
            if e[0]&64:longname={}
            longname[e[0]&31]=e[1:11]+e[14:26]+e[28:32]
            continue
        if e[11]&8:
            longname={};continue
        name=e[:8].decode('ascii').strip();ext=e[8:11].decode('ascii').strip()
        if ext:name+='.'+ext
        if longname:
            name=b''.join(longname[k] for k in sorted(longname)).decode('utf-16-le').split('\0')[0].rstrip('\uffff')
        longname={};name=name.upper()
        result[name]=(e[11],struct.unpack_from('<H',e,26)[0],struct.unpack_from('<I',e,28)[0])
    return result
directory=entries(b[root:root+roots*32]);assert directory['IMAGE'][0]&16
directory=entries(chain(directory['IMAGE'][1]))
reports=[]
for name,start,size in [('adsp',0x9df00000,0x5280000),('adsp_dtb',0x9de80000,0x80000)]:
    matches=[];ota_files={}
    for f in sorted(a.files.glob(name+'.*')):
        if f.suffix!='.mdt' and not (len(f.suffix)==4 and f.suffix[1]=='b' and f.suffix[2:].isdigit()):continue
        attr,c,n=directory[f.name.upper()];saved=chain(c)[:n];local=f.read_bytes()
        ota_files[f.name]=saved
        matches.append({'file':f.name,'bytes':n,'localSHA256':hashlib.sha256(local).hexdigest(),'otaSHA256':hashlib.sha256(saved).hexdigest(),'identical':saved==local})
    layouts=[]
    for source,elf in [('retained',(a.files/(name+'.mdt')).read_bytes()),('saved-ota',ota_files[name+'.mdt'])]:
        assert elf[:6]==b'\x7fELF\x01\x01'
        off=struct.unpack_from('<I',elf,28)[0];ents,n=struct.unpack_from('<HH',elf,42);assert ents==32
        loads=[]
        for i in range(n):
            typ,fo,va,pa,fs,ms,flags,align=struct.unpack_from('<8I',elf,off+i*ents)
            if typ!=1 or not ms or flags&0x7000000==0x2000000:continue
            assert fs<=ms
            segment=name+f'.b{i:02d}'
            if fs:
                payload=(a.files/segment).read_bytes() if source=='retained' else chain(directory[segment.upper()][1])[:directory[segment.upper()][2]]
                assert len(payload)==fs
            loads.append({'index':i,'physical':hex(pa),'fileBytes':fs,'memoryBytes':ms,'flags':hex(flags),'fitsReservation':start<=pa and pa+ms<=start+size})
        assert loads and 0x8bc00000<=start and start+size<=0x8bc00000+0x17580000
        layouts.append({'source':source,'allSegmentsFit':all(x['fitsReservation'] for x in loads),'segments':loads})
    reports.append({'image':name,'reservedStart':hex(start),'reservedEnd':hex(start+size),'files':matches,'layouts':layouts})
print(json.dumps({'status':'AUDITED','scope':'Compare retained and saved OTA bytes and layouts. Does not authenticate signatures or prove live memory ownership.',
                  'modemSHA256':hashlib.sha256(b).hexdigest(),'images':reports},indent=2))

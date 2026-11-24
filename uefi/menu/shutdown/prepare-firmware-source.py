#!/usr/bin/env python3
"""Create an identity-checked RAM firmware source from the original unit backup."""
import argparse, hashlib, json
from pathlib import Path
p=argparse.ArgumentParser()
p.add_argument('--files',type=Path,required=True)
p.add_argument('--audit',type=Path,required=True)
p.add_argument('--output',type=Path,required=True)
a=p.parse_args();audit=json.loads(a.audit.read_text())
assert audit['status']=='PASS' and len(audit['files'])==60
blob=bytearray();records=[]
for record in audit['files']:
    name=record['file'];assert Path(name).name==name and name.startswith('adsp')
    data=(a.files/name).read_bytes();digest=hashlib.sha256(data).hexdigest()
    assert record['matchesDeviceBackup'] and digest==record['sha256']
    blob.extend(bytes((-len(blob))%16));offset=len(blob);blob.extend(data)
    records.append({'name':name,'offset':offset,'size':len(data),'sha256':digest})
assert len(blob)<0x4000000
a.output.mkdir(parents=True,exist_ok=False)
(a.output/'firmware.bin').write_bytes(blob)
lines=['/* Generated from verified original device backup; no OTA substitution. */',
       '#define PAD2_FIRMWARE_SOURCE_OFFSET 0x200000ULL',
       f'#define PAD2_FIRMWARE_SOURCE_BYTES {len(blob)}ULL',
       'typedef struct { CONST CHAR8 *Name; UINT32 Offset,Bytes; UINT8 Digest[32]; } PAD2_FW_FILE;',
       'STATIC CONST PAD2_FW_FILE mPad2FirmwareFiles[]={']
for r in records:
    digest=','.join('0x'+r['sha256'][i:i+2] for i in range(0,64,2))
    lines.append('{"%s",%d,%d,{%s}},'%(r['name'],r['offset'],r['size'],digest))
lines.append('};')
(a.output/'Pad2FirmwareSourceData.h').write_text('\n'.join(lines)+'\n')
(a.output/'manifest.json').write_text(json.dumps({'status':'OFFLINE VERIFIED SOURCE ONLY','sha256':hashlib.sha256(blob).hexdigest(),'bytes':len(blob),'files':records},indent=2)+'\n')

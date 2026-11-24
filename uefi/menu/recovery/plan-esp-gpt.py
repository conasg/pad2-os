#!/usr/bin/env python3
"""Generate host-only proposed GPT copies from pinned live backup metadata.
Never opens a device or installs a table. Filesystem shrink must happen first.
"""
import argparse,hashlib,json,struct,uuid,zlib
from pathlib import Path
PINS={'primary':'eebca89a9054c6d3bc63b319900bd763699678c661e82572a76bd899e79ca124',
      'backup':'d65564aa4db87c394046e4b83042d66fe45c85d54abd1305243b46ec20b08e80'}
SECTOR=4096
LINUX=uuid.UUID('c50709e1-1cc5-4314-be92-56fd918f8261').bytes_le
ESP=uuid.UUID('c12a7328-f81f-11d2-ba4b-00a0c93ec93b').bytes_le

def checked_header(data,offset):
 h=data[offset:offset+SECTOR]
 assert h[:8]==b'EFI PART'
 size=struct.unpack_from('<I',h,12)[0];assert size==92
 copy=bytearray(h[:size]);crc=struct.unpack_from('<I',copy,16)[0];struct.pack_into('<I',copy,16,0)
 assert zlib.crc32(copy)==crc
 return h

def generate(primary,backup):
 for name,data in [('primary',primary),('backup',backup)]:
  if hashlib.sha256(data).hexdigest()!=PINS[name]:raise ValueError('live GPT identity mismatch: '+name)
 p=bytearray(primary);b=bytearray(backup)
 ph=checked_header(p,SECTOR);bh=checked_header(b,len(b)-SECTOR)
 first,last=struct.unpack_from('<QQ',ph,40)
 table_lba,count,width,old_crc=struct.unpack_from('<QIII',ph,72)
 assert width==128 and count>=16
 n=count*width;pos=table_lba*SECTOR
 table=bytearray(p[pos:pos+n]);assert zlib.crc32(table)==old_crc and table==b[:n]
 entries=[table[i*width:(i+1)*width] for i in range(count)]
 matches=[i for i,e in enumerate(entries) if e[16:32]==LINUX];assert matches==[14]
 root=entries[14];start,end=struct.unpack_from('<QQ',root,32)
 assert start==32731904 and end==last==61305850
 slot=next(i for i,e in enumerate(entries) if not any(e));assert slot==15
 esp_start=((last+1-512*1024**2//SECTOR)//256)*256
 assert esp_start==61174528 and esp_start>start
 guid=uuid.uuid5(uuid.UUID(bytes_le=bytes(ph[56:72])),'pad2-esp-after-linux-v1').bytes_le
 assert all(e[16:32]!=guid for e in entries)
 struct.pack_into('<Q',table,14*width+40,esp_start-1)
 new=bytearray(width);new[:16]=ESP;new[16:32]=guid
 struct.pack_into('<QQQ',new,32,esp_start,last,0)
 name='EFI System'.encode('utf-16-le');new[56:56+len(name)]=name
 table[slot*width:(slot+1)*width]=new
 for i in range(count):
  if i not in (14,slot):assert table[i*width:(i+1)*width]==entries[i]
 revised=table[14*width:15*width];assert revised[:40]==root[:40] and revised[48:]==root[48:]
 p[pos:pos+n]=table;b[:n]=table
 for data,offset in [(p,SECTOR),(b,len(b)-SECTOR)]:
  struct.pack_into('<I',data,offset+88,zlib.crc32(table))
  struct.pack_into('<I',data,offset+16,0)
  struct.pack_into('<I',data,offset+16,zlib.crc32(data[offset:offset+92]))
  checked_header(data,offset)
 assert p[:SECTOR]==primary[:SECTOR]
 report={'status':'PROPOSED HOST ARTIFACTS ONLY; do not flash before filesystem shrink and approval',
         'sectorBytes':SECTOR,'linuxStartUnchanged':start,'linuxGuidUnchanged':str(uuid.UUID(bytes_le=LINUX)),
         'linuxOldLastLba':end,'linuxNewLastLba':esp_start-1,'linuxNewBytes':(esp_start-start)*SECTOR,
         'espEntry':slot+1,'espFirstLba':esp_start,'espLastLba':last,'espBytes':(last-esp_start+1)*SECTOR,
         'espGuid':str(uuid.UUID(bytes_le=guid)),'allOtherPartitionEntriesUnchanged':True,
         'primaryWriteLba':0,'primaryWriteBytes':len(p),'backupWriteLba':61305851,'backupWriteBytes':len(b),
         'warning':'No bootloader/UFS write authorization. Updating GPT before shrinking ext4 destroys data.'}
 return bytes(p),bytes(b),report

def main():
 a=argparse.ArgumentParser(description=__doc__);a.add_argument('--primary',type=Path,required=True);a.add_argument('--backup',type=Path,required=True);a.add_argument('--output-dir',type=Path,required=True);o=a.parse_args()
 p,b,r=generate(o.primary.read_bytes(),o.backup.read_bytes());o.output_dir.mkdir(exist_ok=False)
 for name,data in [('primary',p),('backup',b)]:
  (o.output_dir/(name+'.proposed.img')).write_bytes(data);r[name+'SHA256']=hashlib.sha256(data).hexdigest()
 (o.output_dir/'plan.json').write_text(json.dumps(r,indent=2)+'\n');print(json.dumps(r,indent=2))
if __name__=='__main__':main()

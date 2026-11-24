#!/usr/bin/env python3
"""Verify saved PMIC audit artifacts only. No device or network commands."""
import argparse,hashlib,json,re,struct,zlib
from pathlib import Path
sha=lambda b:hashlib.sha256(b).hexdigest()
def extract(b):
 n=struct.unpack_from('<I',b,8)[0];d=zlib.decompressobj(31)
 raw=d.decompress(b[4096:4096+n]);assert d.eof and not d.unconsumed_tail
 return raw,d.unused_data

def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--directory',type=Path,required=True);p.add_argument('--baseline',type=Path,required=True);a=p.parse_args()
 here=Path(__file__).resolve().parent;root=here.parents[2];out=a.directory
 m=json.loads((out/'candidate/manifest.json').read_text());image=(out/'candidate'/next(x.name for x in (out/'candidate').glob('*.img'))).read_bytes()
 baseline=a.baseline.read_bytes();assert sha(baseline)=='d1ff604c2f921e71a87b3d06ed0ad16fd63ab2a161e19ef13b3739b5b9efc1f8'
 assert sha(image)==m['imageSHA256'] and len(image)==201326592
 raw,dtb=extract(image);old,old_dtb=extract(baseline);shim=(out/'SILICIUM_UEFI.fd-bootshim').read_bytes()
 assert raw[0x800000:]==old[0x800000:] and dtb==old_dtb
 assert raw[:16]==shim[:16] and raw[24:len(shim)]==shim[24:] and raw[16:24]==old[16:24]
 assert (out/'built-audit.c').read_bytes()==(here/'Pad2PmicExitAudit.c').read_bytes()
 for frozen in (out/'source-snapshot').glob('*'):
  assert frozen.read_bytes()==(here/frozen.name).read_bytes()
 module=json.loads((out/'built-module-verification.json').read_text());bds=(out/'BdsDxe.efi').read_bytes()
 assert module['bds_sha256']==sha(bds) and module['audit_source_equal'] and module['generated_bds_pe32'] and module['generated_bds_ffs']
 driver=root/'uefi/Binaries-eea/QcomPkg/Drivers/SPMIDxe'
 assert 'PE32|SPMIDxe.patched.efi|*' in (driver/'SPMIDxe.inf').read_text()
 spmi=(driver/'SPMIDxe.patched.efi').read_bytes();assert sha(spmi)=='6190e6a453d74fd4eb2bdc36aa1bfd78aa0f33d87c099deb494ed453f9b4ce70'
 original=(driver/'SPMIDxe.efi').read_bytes()
 assert spmi[:0x154c]==original[:0x154c] and spmi[0x1554:]==original[0x1554:]
 assert spmi[0x154c:0x1554]==bytes.fromhex('e0031f2ac0035fd6')
 pe=struct.unpack_from('<I',spmi,60)[0];assert struct.unpack_from('<Q',spmi,pe+48)[0]==0
 off,size=struct.unpack_from('<II',spmi,pe+24+112+40);end=off+size;text_relocs=[];relocs=[]
 while off<end:
  page,n=struct.unpack_from('<II',spmi,off)
  if not n:break
  assert n>=8 and off+n<=end
  for value in struct.unpack_from('<'+'H'*((n-8)//2),spmi,off+8):
   if not value>>12:continue
   assert value>>12==10
   at=page+(value&4095);relocs.append(at)
   if 0x1000<=at<0x7000:text_relocs.append(at)
  off+=n
 source=(here/'Pad2PmicExitAudit.c').read_text()
 body=re.search(r'mAuditTextRelocations\[\]=\{([^}]+)\}',source).group(1)
 assert text_relocs==[int(x,16) for x in body.split(',')]
 expected='9d74cea4f4db1e06875713ca2ded73bd3bcc23314e5796010823f058cc4c973e'
 results=[]
 for base in (0x40000000,0x140000000):
  b=bytearray(spmi)
  for at in relocs:struct.pack_into('<Q',b,at,struct.unpack_from('<Q',b,at)[0]+base)
  assert sha(b[0x1000:0x7000])!=expected
  for at in text_relocs:struct.pack_into('<Q',b,at,struct.unpack_from('<Q',b,at)[0]-base)
  assert sha(b[0x1000:0x7000])==expected
  b[0x1004]^=1;assert sha(b[0x1000:0x7000])!=expected
  results.append({'base':hex(base),'normalized_text_matches':True,'changed_code_refused':True})
 report={'status':'PASS','image_sha256':sha(image),'candidate_bytes':len(image),'container_roundtrip':True,'native_dtb_preserved':True,'inert_os_payloads_preserved':True,'built_source_equal':True,'built_module_equal':True,'native_spmi_embedded':module['spmi_embedded_in_this_fv'],'text_relocations':list(map(hex,text_relocs)),'relocation_checks':results}
 (out/'container-verification.json').write_text(json.dumps(report,indent=2)+'\n');print('PASS: exact image/build, loading contract, inert payloads and relocation-correct native identity')
if __name__=='__main__':main()

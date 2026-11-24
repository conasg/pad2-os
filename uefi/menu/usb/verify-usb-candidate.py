#!/usr/bin/env python3
"""Verify the packaged USB candidate independently of build-time descriptions.

No tablet or removable-media access. Native loader/AVB execution is a separate
retained report; this verifies container bytes, baseline preservation and pins.
"""
import argparse,hashlib,json,struct,zlib,re
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--directory',type=Path,required=True);p.add_argument('--baseline',type=Path,required=True);p.add_argument('--firmware',type=Path,required=True);a=p.parse_args()
sha=lambda b:hashlib.sha256(b).hexdigest()
d=a.directory;m=json.loads((d/'candidate/manifest.json').read_text());files=list((d/'candidate').glob('*.img'));assert len(files)==1
b=files[0].read_bytes();old=a.baseline.read_bytes();assert sha(b)==m['imageSHA256'] and sha(old)==m['baselineSHA256'];assert len(b)==m['imageBytes']==201326592

def extract(data):
 n=struct.unpack_from('<I',data,8)[0];decoder=zlib.decompressobj(31);raw=decoder.decompress(data[4096:4096+n]);assert decoder.eof and not decoder.unconsumed_tail
 dtb=decoder.unused_data;assert dtb[:4]==bytes.fromhex('d00dfeed') and len(dtb)==struct.unpack_from('>I',dtb,4)[0];return n,raw,dtb
n,raw,dtb=extract(b);_,base,base_dtb=extract(old);assert n==m['kernelBytes'];assert len(raw)==m['decodedSpan']==len(base)==176160768;assert sha(raw)==m['decodedSHA256'];assert dtb==base_dtb and sha(dtb)==m['nativeDtbSHA256']
f=struct.unpack_from('<8s13Q',raw,0x800000);f0=struct.unpack_from('<8s13Q',base,0x800000);assert f[0]==b'PAD2EFI3' and f0[0]==b'PAD2EFI2';assert f[1]==f0[1] and f[10:]==f0[10:];assert f[2:10]==(0,)*8
android=0x800000+f[10];assert raw[android:]==base[android:];assert sha(raw[android:android+f[11]])==m['androidSHA256'];assert raw[8:24]==base[8:24] and raw[56:60]==b'ARM\x64'
fw=a.firmware.read_bytes();source=m['firmwareSource'];start=0x800000+source['offset'];assert len(fw)==source['bytes'] and sha(fw)==source['sha256'];assert raw[start:start+len(fw)]==fw
# Every byte removed from the four Linux extents is zero except the single
# exact firmware bundle deliberately replacing part of the first extent.
for i in range(2,10,2):
 offset,size=f0[i:i+2];at=0x800000+offset;expected=bytearray(size)
 if at==start:expected[:len(fw)]=fw
 assert raw[at:at+size]==expected
shim=(d/'SILICIUM_UEFI.fd-bootshim').read_bytes();assert sha(shim)==m['firmwareShimSHA256'];assert raw[:16]==shim[:16] and raw[24:len(shim)]==shim[24:]
power=json.loads((d/'storage-sources/Pad2UsbPowerNativeOffsets.json').read_text());inputs=[]
for row,filename in zip(power,['PmicGlinkDxe.shutdown-test.efi','PILProxyDxe.usb-guard.efi']):
 data=(d/filename).read_bytes();assert sha(data)==row['sha256'] and len(data)==row['bytes'];inputs.append({'file':filename,'sha256':sha(data)})
sources=Path(__file__).resolve().parent
for name in ['Pad2UsbNativeRelease.h','Pad2UsbTrace.h','Pad2UsbTraceUi.h','UsbBootAudit.c','Pad2UsbPortSnapshot.h','Pad2UsbPortAuditUi.h','Pad2UsbPower.h','Pad2UsbPowerSession.h','Pad2UsbHostQuiesce.h','Pad2UsbPilStop.h','Pad2UsbOsRestore.h','Pad2UsbOsRestorePolicy.h','Pad2UsbHandoff.h','Pad2UsbHost.h','Pad2UsbMenu.h']:
 assert (d/'storage-sources'/name).read_bytes()==(sources/name).read_bytes()
shutdown='SHUTDOWN_DIAGNOSTICS' in power[0]['symbols']
if shutdown:
 versions={'2daa3cbd89d4c3befb96409b264c5b6e85c0552be39965ccc8988877d3305f88':54404,'551df7fa1ddea529396937552dfc1f8b81d837daa61e0416fbec3ca9d3e2382f':55452,'a0abc469151161efb8d6f296bb6ad94789eb4af2b77ed3f524f83f26bb83ad1c':55452,'8190b2ae4f977c152712042f11fe0215357c407c9cd16f7b14d2b7de98cdd67a':55452,'291d1e960c6298eed1624cd0bd2fb561fd8b00255e5579b60f713eab8d32c203':55452}
 assert power[0]['sha256'] in versions
 diagnostics=versions[power[0]['sha256']]
 assert (d/'storage-sources/Pad2UsbShutdown.h').read_bytes()==(sources/'Pad2UsbShutdown.h').read_bytes()
 assert f'#define PAD2_USB_PMIC_SHUTDOWN_DIAGNOSTICS_RVA 0x{diagnostics:x}' in (d/'storage-sources/Pad2UsbPowerNativeOffsets.h').read_text()
 offsets=(d/'storage-sources/Pad2UsbPowerNativeOffsets.h').read_text()
 pmic=(d/'PmicGlinkDxe.shutdown-test.efi').read_bytes()
 windows=[('Notify',0xd008),('Diagnostics',diagnostics)]
 if 'SHUTDOWN_SUBMIT_DIAGNOSTICS' in power[0]['symbols']:
  assert power[0]['sha256'] in ('551df7fa1ddea529396937552dfc1f8b81d837daa61e0416fbec3ca9d3e2382f','a0abc469151161efb8d6f296bb6ad94789eb4af2b77ed3f524f83f26bb83ad1c','8190b2ae4f977c152712042f11fe0215357c407c9cd16f7b14d2b7de98cdd67a','291d1e960c6298eed1624cd0bd2fb561fd8b00255e5579b60f713eab8d32c203')
  assert f'#define PAD2_USB_PMIC_SHUTDOWN_SUBMIT_DIAGNOSTICS_RVA 0x{55760:x}' in offsets
  windows.append(('Submit',55760))
 for name,at in windows:
  match=re.search(r'mPad2Shutdown'+name+r'Code\[32\]=\{([^}]*)\};',offsets);assert match
  code=bytes(int(x) for x in match.group(1).split(',') if x)
  assert len(code)==32 and code==pmic[at:at+32]
hostmeta=d/'storage-sources/Pad2UsbHostImages.json'
if hostmeta.exists():
 header=(d/'storage-sources/Pad2UsbHostImages.h').read_text()
 for row in json.loads(hostmeta.read_text()):
  match=re.search(r'Pad2Usb'+row['name']+r'Image\[\]=\{([^}]*)\};',header);assert match
  data=bytes(int(v) for v in match.group(1).split(',') if v);assert sha(data)==row['sha256'] and len(data)==row['bytes']
  if row['name']=='Pci':
   assert row['sha256'] in ['93ab53024f26a49ee73e4541a687986e1117a257bab30f62791404e41753af89','f223482caf1e5ecccc16b69e9e4d8064c1a75b7d562566aaa61948f47cd35ea2']
   if row['sha256'].startswith('905f6955'):assert '#define PAD2_USB_DMA_IMAGE_BYTES 49152' in header and '#define PAD2_USB_DMA_MAP_RVA 0xa000' in header
built=(d/'built-Pad2RamBoot.c').read_text();assert '#define PAD2_USB_FIRMWARE 1' in built and '#define PAD2_SHUTDOWN_NOTIFY 1' not in built;assert 'if (Choice == 1) Pad2BootAndroidNative();' in built
r={'status':'PASS','candidateSHA256':sha(b),'imageBytes':len(b),'kernelBytes':n,'decodedBytes':len(raw),'firmwareBundleSHA256':sha(fw),'nativeDtbSHA256':sha(dtb),'androidAndFdtWorkspaceUnchanged':True,'embeddedLinuxDescriptorsRemoved':True,'shutdownMenuSourceAndOffsetsChecked':shutdown,'nativeInputs':inputs,'limits':'Offline byte/source verification; tablet power/role/native cleanup remains unqualified.'}
(d/'container-verification.json').write_text(json.dumps(r,indent=2)+'\n');print(json.dumps(r,indent=2))

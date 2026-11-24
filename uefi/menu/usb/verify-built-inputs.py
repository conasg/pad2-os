#!/usr/bin/env python3
"""Reconcile isolated build inputs and generated FFS sections, read-only."""
import argparse,hashlib,json,re,struct,uuid
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--work',type=Path,required=True);p.add_argument('--directory',type=Path,required=True);p.add_argument('--sources',type=Path,required=True);a=p.parse_args()
sha=lambda b:hashlib.sha256(b).hexdigest();inc=(a.work/'Platforms/OnePlus/caihongPkg/Include/DXE.inc').read_text();drivers=a.work/'Binaries/caihong/QcomPkg/Drivers';ffs=a.work/'Build/caihongPkg/RELEASE_CLANGPDB/FV/Ffs';rows=[]
isolation=[]
pins={'HALIOMMUDxe/HALIOMMUDxe.efi':'6b7cf24417a08ea86f23ec0574e421758fe234e1c3ab82737227c6e2d2420d44','TzDxe/ScmDxeCompat.efi':'17080673bd72743fb1fb5b31531ba907ab1d6a7aa6ce0689e04f2c26a44459e0','PILDxe/PILDxe.efi':'83ad0edd3ee21ee20be2f275d6e32d7fd52b1080cee0b1dd1795a3cd604eb7b3'}
metadata=json.loads((a.directory/'storage-sources/Pad2UsbPowerNativeOffsets.json').read_text());scm=[r for r in metadata if r['name']=='SCM'];assert len(scm)<=1
if scm:
 assert scm[0]['sha256']=='5db2ac62ced802d8afd8e6210c96853b750edc3119c57ebd96d22f568204aa75';pins['TzDxe/ScmDxeCompat.efi']=scm[0]['sha256']
pins.update({'PmicGlinkDxe/PmicGlinkDxe.efi':metadata[0]['sha256'],'PILProxyDxe/PILProxyDxe.efi':metadata[1]['sha256']})
if any(r['name'].startswith('DSP-') for r in metadata):
 for name in ['DXE.inc','APRIORI.inc']:
  included=(a.work/'Platforms/OnePlus/caihongPkg/Include'/name).read_text()
  assert 'Smp2pDxe' not in included and 'SSRDxe' not in included,'Competing DSP lifecycle owner still dispatched: '+name
 assert (a.directory/'dsp-isolation.json').exists()
 fv=(a.work/'Build/caihongPkg/RELEASE_CLANGPDB/FV/FVMAIN.Fv').read_bytes()
 assert fv[40:44]==b'_FVH'
 end=struct.unpack_from('<Q',fv,32)[0];assert end<=len(fv)
 at=(struct.unpack_from('<H',fv,48)[0]+7)&~7;names=[]
 while at+24<=end and fv[at:at+24]!=bytes([255])*24:
  size=int.from_bytes(fv[at+20:at+23],'little');header=24
  if size==0xffffff:
   assert at+32<=end and fv[at+19]&1;size=struct.unpack_from('<Q',fv,at+24)[0];header=32
  assert header<=size<=end-at
  names.append(str(uuid.UUID(bytes_le=fv[at:at+16])).lower());at=(at+size+7)&~7
 for driver in ['Smp2pDxe','SSRDxe']:
  inf=(drivers/driver/(driver+'.inf')).read_text();guid=re.search(r'FILE_GUID\s*=\s*([-A-Fa-f0-9]+)',inf).group(1)
  assert guid.lower() not in names,'Competing owner still emitted into FV: '+driver
  isolation.append({'driver':driver,'absentFromDxeAndApriori':True,'absentFromActualFvFileList':True,'guid':guid})
 pins.update({'SmemDxe/SmemDxe.efi':'cc8d958a7fe5a01e31c0eddb52e2f11747adebf36273bf103c48ae531a1e5c79','IPCCDxe/IPCCDxe.efi':'9a022d49174c555b3a298fbcbd1783df87154226cbc78368b93e5db273f16539'})
 assert (a.directory/'storage-sources/Pad2DspNativePins.h').read_bytes()==(a.work/'Silicon/Silicium/SiliciumPkg/Library/BootManagerLib/Pad2DspNativePins.h').read_bytes()
 assert b'#define PAD2_DSP_STOP_HANDSHAKE 1' in (a.directory/'storage-sources/Pad2UsbPowerNativeOffsets.h').read_bytes()
for name,pin in pins.items():
 file=drivers/name;binary=file.read_bytes();assert sha(binary)==pin;inf=file.with_suffix('.inf');text=inf.read_text();assert str(Path(name).with_suffix('.inf')) in inc and f'PE32|{file.name}|' in text
 guid=re.search(r'FILE_GUID\s*=\s*([-A-Fa-f0-9]+)',text).group(1);sections=list(ffs.glob(guid+'*/*pe32'));assert len(sections)==1;section=sections[0].read_bytes();assert section[3]==0x10 and section[4:]==binary
 packaged=list(sections[0].parent.glob('*.ffs'));assert len(packaged)==1 and binary in packaged[0].read_bytes()
 rows.append({'driver':name,'sha256':pin,'includedByInf':True,'generatedPe32SectionEqual':True,'generatedFfsContainsExactImage':True})
lib=a.work/'Silicon/Silicium/SiliciumPkg/Library/BootManagerLib';names=['Pad2DspIpcRoute.h','Pad2DspStop.h','Pad2DspStopPolicy.h','Pad2ScmObserver.h','Pad2UsbNativeRelease.h','Pad2UsbTrace.h','Pad2UsbTraceUi.h','UsbBootAudit.c','Pad2UsbPortSnapshot.h','Pad2UsbPortAuditUi.h','Pad2UsbPower.h','Pad2UsbPowerSession.h','Pad2UsbHostQuiesce.h','Pad2UsbPowerTypes.h','Pad2UsbPilStop.h','Pad2UsbOsRestore.h','Pad2UsbOsRestorePolicy.h','Pad2UsbHandoff.h','Pad2UsbHost.h','Pad2UsbMenu.h']
shutdown=[]
if 'SHUTDOWN_DIAGNOSTICS' in metadata[0]['symbols']:
 versions={'2daa3cbd89d4c3befb96409b264c5b6e85c0552be39965ccc8988877d3305f88':54404,'551df7fa1ddea529396937552dfc1f8b81d837daa61e0416fbec3ca9d3e2382f':55452,'a0abc469151161efb8d6f296bb6ad94789eb4af2b77ed3f524f83f26bb83ad1c':55452,'8190b2ae4f977c152712042f11fe0215357c407c9cd16f7b14d2b7de98cdd67a':55452,'291d1e960c6298eed1624cd0bd2fb561fd8b00255e5579b60f713eab8d32c203':55452}
 assert metadata[0]['sha256'] in versions
 diagnostics=versions[metadata[0]['sha256']]
 names.append('Pad2UsbShutdown.h')
 offsets=(lib/'Pad2UsbPowerNativeOffsets.h').read_text()
 assert f'#define PAD2_USB_PMIC_SHUTDOWN_DIAGNOSTICS_RVA 0x{diagnostics:x}' in offsets
 assert (lib/'Pad2UsbPowerNativeOffsets.h').read_bytes()==(a.directory/'storage-sources/Pad2UsbPowerNativeOffsets.h').read_bytes()
 pmic=(drivers/'PmicGlinkDxe/PmicGlinkDxe.efi').read_bytes()
 windows=[('Notify',0xd008),('Diagnostics',diagnostics)]
 if 'SHUTDOWN_SUBMIT_DIAGNOSTICS' in metadata[0]['symbols']:
  assert metadata[0]['sha256'] in ('551df7fa1ddea529396937552dfc1f8b81d837daa61e0416fbec3ca9d3e2382f','a0abc469151161efb8d6f296bb6ad94789eb4af2b77ed3f524f83f26bb83ad1c','8190b2ae4f977c152712042f11fe0215357c407c9cd16f7b14d2b7de98cdd67a','291d1e960c6298eed1624cd0bd2fb561fd8b00255e5579b60f713eab8d32c203')
  assert f'#define PAD2_USB_PMIC_SHUTDOWN_SUBMIT_DIAGNOSTICS_RVA 0x{55760:x}' in offsets
  windows.append(('Submit',55760))
 for name,at in windows:
  match=re.search(r'mPad2Shutdown'+name+r'Code\[32\]=\{([^}]*)\};',offsets);assert match
  code=bytes(int(x) for x in match.group(1).split(',') if x)
  assert len(code)==32 and code==pmic[at:at+32]
 power=(a.sources.parent/'storage/Pad2PowerActions.h').read_text()
 needle='  if(Action>=PAD2_POWER_ACTION_COUNT)return EFI_INVALID_PARAMETER;'
 assert power.count(needle)==1
 expected=power.replace(needle,needle+'\n  Pad2DiagnosticScreen();')
 assert (lib/'Pad2PowerActions.h').read_text()==expected
 # Check emitted PE bytes, not only the copied header or preprocessor intent.
 marker='Shutdown delivery was not started.'.encode('utf-16le')
 shutdown=[str(f.relative_to(ffs)) for f in ffs.glob('*/*.pe32') if marker in f.read_bytes()]
 assert shutdown,'Menu shutdown path not emitted into an actual PE32 section'
for name in names:assert (lib/name).read_bytes()==(a.sources/name).read_bytes()==(a.directory/'storage-sources'/name).read_bytes()
built=(lib/'Pad2RamBoot.c').read_bytes();assert built==(a.directory/'built-Pad2RamBoot.c').read_bytes();assert b'#define PAD2_USB_FIRMWARE 1' in built and b'#define PAD2_SHUTDOWN_NOTIFY 1' not in built
hostrows=[]
if (a.directory/'storage-sources/Pad2UsbHostImages.json').exists():
 header=(a.directory/'storage-sources/Pad2UsbHostImages.h').read_bytes();assert header==(lib/'Pad2UsbHostImages.h').read_bytes()
 pefiles=list(ffs.glob('*/*.pe32'))
 for row in json.loads((a.directory/'storage-sources/Pad2UsbHostImages.json').read_text()):
  text=header.decode();match=re.search(r'Pad2Usb'+row['name']+r'Image\[\]=\{([^}]*)\};',text);assert match
  blob=bytes(int(v) for v in match.group(1).split(',') if v);assert sha(blob)==row['sha256']
  contains=[str(p.relative_to(ffs)) for p in pefiles if blob in p.read_bytes()];assert contains,row['name']
  hostrows.append({'name':row['name'],'sha256':row['sha256'],'embeddedInGeneratedPe32':contains})
print(json.dumps({'status':'PASS','nativeDrivers':rows,'isolatedDspOwners':isolation,'embeddedHostDrivers':hostrows,'shutdownMenuEmittedInPe32':shutdown,'matchedProductionSources':{n:sha((lib/n).read_bytes()) for n in names}},indent=2))

#!/usr/bin/env python3
"""Bind the USB lifecycle adapter to two exact offline-qualified native images."""
import argparse,hashlib,json,struct
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--power',type=Path,required=True);p.add_argument('--proxy',type=Path,required=True);p.add_argument('--scm',type=Path);p.add_argument('--dsp-stop-handshake',action='store_true');p.add_argument('--session-log',action='store_true',help='diagnostic: the menu reads the gate event ring (log screen before an OS, chboot.usblog= for Linux)');p.add_argument('--output',type=Path,required=True);a=p.parse_args();rows=[];h=[]
power_pin=hashlib.sha256(a.power.read_bytes()).hexdigest()
assert power_pin in ('4781f39321cebca31fe84497e185628847867fca4d9f1b37cfe1900da13e75d3',
 '2daa3cbd89d4c3befb96409b264c5b6e85c0552be39965ccc8988877d3305f88',
 '551df7fa1ddea529396937552dfc1f8b81d837daa61e0416fbec3ca9d3e2382f',
 'a0abc469151161efb8d6f296bb6ad94789eb4af2b77ed3f524f83f26bb83ad1c',
 '8190b2ae4f977c152712042f11fe0215357c407c9cd16f7b14d2b7de98cdd67a',
 '291d1e960c6298eed1624cd0bd2fb561fd8b00255e5579b60f713eab8d32c203'), 'unqualified USB power input'
assert not a.session_log or power_pin=='291d1e960c6298eed1624cd0bd2fb561fd8b00255e5579b60f713eab8d32c203', '--session-log needs gate r6'
for label,file,pin,names in [
 ('PMIC',a.power,power_pin,{'REQUEST':'usb_power_request','SOURCE':'usb_power_source','CLOSE':'usb_power_close','DIAGNOSTICS':'usb_power_diagnostics',**({'SUBMIT_DIAGNOSTICS':'usb_power_submit_diagnostics'} if power_pin in ('a0abc469151161efb8d6f296bb6ad94789eb4af2b77ed3f524f83f26bb83ad1c','8190b2ae4f977c152712042f11fe0215357c407c9cd16f7b14d2b7de98cdd67a','291d1e960c6298eed1624cd0bd2fb561fd8b00255e5579b60f713eab8d32c203') else {}),**({'EVENTS':'usb_power_events'} if a.session_log else {})}),
 ('PROXY',a.proxy,'f708fc82cfc97365320bd1b13ff5944b0133d68f6dba19a55df501632b27ae70',{'ARM':'usb_proxy_arm','STATUS':'usb_proxy_status','STOP_BEGIN':'usb_proxy_stop_begin'})]:
 b=file.read_bytes();assert hashlib.sha256(b).hexdigest()==pin
 m=json.loads(file.with_name('manifest.json').read_text());assert m['outputSHA256']==pin
 h.append(f'#define PAD2_USB_{label}_IMAGE_BYTES {len(b)}')
 for key,symbol in names.items():
  value=m['symbols'][symbol];assert 0<value<len(b)-32;h.append(f'#define PAD2_USB_{label}_{key}_RVA 0x{value:x}')
 rows.append({'name':label,'sha256':pin,'bytes':len(b),'symbols':{key:m['symbols'][symbol] for key,symbol in names.items()}})
 if label=='PMIC':
  h.append('#define PAD2_USB_PMIC_RX_BRANCH 0x%08x'%struct.unpack_from('<I',b,0x26b0)[0])
  versions={
   '2daa3cbd89d4c3befb96409b264c5b6e85c0552be39965ccc8988877d3305f88':('37bdfb27552f0b99f9ecc2f18a548b0c4cbd298feedeb743caa4d74b71c5683a',54404,None),
   'a0abc469151161efb8d6f296bb6ad94789eb4af2b77ed3f524f83f26bb83ad1c':('d9af21a026e17cb558d20ecad758021b5f1ef6bc189cc4c0dd0c87f48af2a5f1',55452,55760),
   '8190b2ae4f977c152712042f11fe0215357c407c9cd16f7b14d2b7de98cdd67a':('d9af21a026e17cb558d20ecad758021b5f1ef6bc189cc4c0dd0c87f48af2a5f1',55452,55760),
   '291d1e960c6298eed1624cd0bd2fb561fd8b00255e5579b60f713eab8d32c203':('d9af21a026e17cb558d20ecad758021b5f1ef6bc189cc4c0dd0c87f48af2a5f1',55452,55760),
   '551df7fa1ddea529396937552dfc1f8b81d837daa61e0416fbec3ca9d3e2382f':('d9af21a026e17cb558d20ecad758021b5f1ef6bc189cc4c0dd0c87f48af2a5f1',55452,55760)}
  if pin in versions:
   previous,diagnostics,submit=versions[pin]
   assert m['inputSHA256']==previous
   assert m['shutdownSymbols']['shutdown_notify']==0xd008 and m['shutdownSymbols']['shutdown_diagnostics']==diagnostics
   assert struct.unpack_from('<Q',b,0xb0b8+19*8)[0]==0x1ce0
   h.append(f'#define PAD2_USB_PMIC_SHUTDOWN_DIAGNOSTICS_RVA 0x{diagnostics:x}')
   for name,at in [('Notify',0xd008),('Diagnostics',diagnostics)]:
    h.append('STATIC CONST UINT8 mPad2Shutdown'+name+'Code[32]={'+','.join(str(x) for x in b[at:at+32])+'};')
   rows[-1]['symbols']['SHUTDOWN_DIAGNOSTICS']=diagnostics
   if submit is not None:
    assert m['shutdownSymbols']['shutdown_submit_diagnostics']==submit and 0<submit<len(b)-32
    h.append(f'#define PAD2_USB_PMIC_SHUTDOWN_SUBMIT_DIAGNOSTICS_RVA 0x{submit:x}')
    h.append('STATIC CONST UINT8 mPad2ShutdownSubmitCode[32]={'+','.join(str(x) for x in b[submit:submit+32])+'};')
    rows[-1]['symbols']['SHUTDOWN_SUBMIT_DIAGNOSTICS']=submit
 else:h.append('STATIC CONST UINT32 mPad2UsbProxyPatches[][2]={'+','.join('{0x%x,0x%x}'%(int(c['rva'],16),int.from_bytes(bytes.fromhex(c['after']),'little')) for c in m['changes'])+'};')
if a.scm:
 b=a.scm.read_bytes();pin='5db2ac62ced802d8afd8e6210c96853b750edc3119c57ebd96d22f568204aa75';assert hashlib.sha256(b).hexdigest()==pin
 m=json.loads(a.scm.with_name('manifest.json').read_text());assert m['outputSHA256']==pin and m['inputSHA256']=='17080673bd72743fb1fb5b31531ba907ab1d6a7aa6ce0689e04f2c26a44459e0'
 for name,digest in m['sourceSHA256'].items():assert hashlib.sha256(Path(__file__).with_name(name).read_bytes()).hexdigest()==digest
 h.append(f'#define PAD2_USB_SCM_IMAGE_BYTES {len(b)}')
 names={'ARM':'scm_stop_observer_arm','SNAPSHOT':'scm_stop_observer_snapshot','DISARM':'scm_stop_observer_disarm'}
 for key,name in names.items():h.append(f'#define PAD2_USB_SCM_{key}_RVA 0x{m["symbols"][name]:x}')
 h.append('#define PAD2_USB_SCM_BRANCH 0x%08x'%struct.unpack_from('<I',b,0x6fcc)[0])
 rows.append({'name':'SCM','sha256':pin,'bytes':len(b),'symbols':{key:m['symbols'][name] for key,name in names.items()}})
if a.dsp_stop_handshake:h.append('#define PAD2_DSP_STOP_HANDSHAKE 1')
native=Path(__file__).resolve().parents[2]/'Binaries-eea/QcomPkg/Drivers'
dsp=[]
for label,name,pin,offset in [
 ('Smem','SmemDxe/SmemDxe.efi','cc8d958a7fe5a01e31c0eddb52e2f11747adebf36273bf103c48ae531a1e5c79',0x14ac),
 ('Ipc','IPCCDxe/IPCCDxe.efi','9a022d49174c555b3a298fbcbd1783df87154226cbc78368b93e5db273f16539',0x2574),
 ('GlinkSignal','GLinkDxe/GLinkDxe.efi','f8f9778affcfbadf0fcd7e279eda5e949064e73e0bc88b55ec10ffb5eab5cb72',0x5128)]:
 b=(native/name).read_bytes();assert hashlib.sha256(b).hexdigest()==pin
 dsp.append('STATIC CONST UINT8 mPad2Dsp'+label+'Code[32]={'+','.join(str(x) for x in b[offset:offset+32])+'};')
 if label=='Ipc':dsp.append('STATIC CONST UINT8 mPad2DspIpcClients[256]={'+','.join(str(x) for x in b[0x7110:0x7210])+'};')
 if a.dsp_stop_handshake:rows.append({'name':'DSP-'+label,'sha256':pin,'bytes':len(b),'codeRva':offset})
b=(native/'Smp2pDxe/Smp2pDxe.efi').read_bytes();assert hashlib.sha256(b).hexdigest()=='640ff00e68920d1447564d42267a203b9aea0dab2fbcb52e2db9670264ef8e70'
dsp.append('STATIC CONST UINT8 mPad2DspSmpGuidBytes[16]={'+','.join(str(x) for x in b[0x8058:0x8068])+'};')
a.output.with_name('Pad2DspNativePins.h').write_text('\n'.join(dsp)+'\n')
a.output.write_text('\n'.join(h)+'\n');a.output.with_suffix('.json').write_text(json.dumps(rows,indent=2)+'\n')

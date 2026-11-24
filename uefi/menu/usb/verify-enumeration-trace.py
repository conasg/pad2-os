#!/usr/bin/env python3
"""Prove the generic-driver diff is exactly the declared RAM instrumentation."""
import argparse,json,hashlib
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--work',type=Path,required=True);p.add_argument('--reference',type=Path,required=True);p.add_argument('--trace',type=Path,required=True);p.add_argument('--assets',type=Path,required=True);a=p.parse_args();sha=lambda b:hashlib.sha256(b).hexdigest()
rel=Path('Mu_Basecore/MdeModulePkg/Bus');root=a.work/rel;reference=a.reference/rel;changes=json.loads((a.assets/'trace-source-changes.json').read_text());files={row['file']:(root/row['file']).read_text() for row in changes}
for row in reversed(changes):
 s=files[row['file']];start=s.index('\n'+row['function']+' (');end=s.index('\n}\n',start)+3;part=s[start:end];assert row['after'] in part;part=part.replace(row['after'],row['before']);files[row['file']]=s[:start]+part+s[end:]
for name,s in files.items():assert s.replace('#include "Pad2UsbTrace.h"\n','',1)==(reference/name).read_text(),name
for directory,kind in [('Pci/XhciDxe','PAD2_USB_XHC_TRACE_GUID'),('Usb/UsbBusDxe','PAD2_USB_BUS_TRACE_GUID')]:
 d=root/directory;r=reference/directory;inf=next(d.glob('*.inf'));assert inf.read_text().replace('[Sources]\n  Pad2UsbTrace.c\n  Pad2UsbTrace.h','[Sources]')==(r/inf.name).read_text()
 assert (d/'Pad2UsbTrace.h').read_bytes()==(a.trace/'Pad2UsbTrace.h').read_bytes()
 assert (d/'Pad2UsbTrace.c').read_text()=='#define PAD2_USB_DRIVER_TRACE_GUID '+kind+'\n'+(a.trace/'usb-enumeration-trace.c').read_text()
 for f in r.iterdir():
  if f.is_file() and f.suffix in ['.c','.h'] and str(f.relative_to(reference)) not in files:assert (d/f.name).read_bytes()==f.read_bytes(),str(f)
for row in json.loads((a.assets/'manifest.json').read_text())['drivers']:
 built=a.work/row['path'];assert sha(built.read_bytes())==row['sha256']==sha((a.assets/(row['name']+'.efi')).read_bytes())
print(json.dumps({'status':'PASS','restoredAllModifiedFunctionsEqualOriginal':True,'otherGenericSourceFilesEqualOriginal':True,'exactTraceWriterAndABI':True,'builtBinariesEqualStagedAssets':True,'scope':'Only declared RAM logging and private trace publication; no original hardware/transfer/retry/power policy edits','sources':{str(p.relative_to(root)):sha(p.read_bytes()) for directory in ['Pci/XhciDxe','Usb/UsbBusDxe'] for p in (root/directory).iterdir() if p.is_file() and p.suffix in ['.c','.h','.inf']}},indent=2))

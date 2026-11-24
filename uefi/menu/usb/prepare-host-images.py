#!/usr/bin/env python3
"""Pin native inputs and freshly source-built standard USB driver assets."""
import argparse,hashlib,json
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--pci-dma',type=Path);p.add_argument('--assets',type=Path,required=True);p.add_argument('--native',type=Path,required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args()
inputs=[('Config',a.native/'UsbConfigDxe/UsbConfigDxe.efi','1a2cad0c3860e983b855de5c5ded8e77a32cea525f0a4715c18579692bd4963a'),('Pci',a.native/'XhciPciEmulationDxe/XhciPciEmulationDxe.efi',None)]
# Native PCI emulation is immutable input, with explicit unit-source pin.
pci_pin=''
drivers=json.loads((a.assets/'manifest.json').read_text())['drivers']
actual={r['name']:r['sha256'] for r in drivers}
allowed=[
 {'XhciDxe':'ac33e8df6667c9b90a2d49342927c8071fbd033bd89c44256e1018764fa28985','UsbBusDxe':'d0e7bd26b76bb1a167b246132658972afac6325cdba72a33f2c2a7a9c72bc077','UsbMassStorageDxe':'ab11eee2f0beabf1f48507cd0b6be7c9091e9343817d3ce1e2be3dd6a4a8a64b'},
 {'XhciDxe':'d128535d5cf0ced9a294e82030aa83cbfa32840c589096c866659cd8865831e4','UsbBusDxe':'3f1b7d28c33420e916824813b8d259004c9ece51c70501d940639168a4b9b4ba','UsbMassStorageDxe':'ab11eee2f0beabf1f48507cd0b6be7c9091e9343817d3ce1e2be3dd6a4a8a64b'},
 {'XhciDxe':'7ecb9493f4237c7ff7789ea72dcc0db2d161eaff1ddb934bf99e3730a221f77e','UsbBusDxe':'d0e7bd26b76bb1a167b246132658972afac6325cdba72a33f2c2a7a9c72bc077','UsbMassStorageDxe':'ab11eee2f0beabf1f48507cd0b6be7c9091e9343817d3ce1e2be3dd6a4a8a64b'}]
assert len(drivers)==3 and actual in allowed,'unqualified standard USB driver set'
for row in drivers:
 kind={'XhciDxe':'Xhci','UsbBusDxe':'Bus','UsbMassStorageDxe':'Mass'}[row['name']]
 inputs.append((kind,a.assets/(row['name']+'.efi'),row['sha256']))
# No arbitrary source injection: obtain native PCI pin from repository manifest.
native_manifest=a.native.parent.parent.parent/'usb-host-native-pins.json'
pins=json.loads(native_manifest.read_text());inputs[1]=(inputs[1][0],inputs[1][1],pins['XhciPciEmulationDxe'])
rows=[];header=[]
if a.pci_dma:
 blob=a.pci_dma.read_bytes();pin='f223482caf1e5ecccc16b69e9e4d8064c1a75b7d562566aaa61948f47cd35ea2';assert hashlib.sha256(blob).hexdigest()==pin
 meta=json.loads(a.pci_dma.with_name('manifest.json').read_text());assert meta['outputSHA256']==pin and meta['inputSHA256']==pins['XhciPciEmulationDxe']
 inputs[1]=('Pci',a.pci_dma,pin);header.append('#define PAD2_USB_DMA_IMAGE_BYTES %u'%len(blob))
 for label,symbol in [('MAP','usb_dma_map'),('UNMAP','usb_dma_unmap'),('DIAGNOSTICS','usb_dma_diagnostics')]:header.append('#define PAD2_USB_DMA_%s_RVA 0x%x'%(label,meta['symbols'][symbol]))

for name,path,pin in inputs:
 blob=path.read_bytes();h=hashlib.sha256(blob).hexdigest();assert h==pin,(name,h,pin)
 rows.append({'name':name,'sha256':h,'bytes':len(blob),'path':str(path)})
 header.append('STATIC CONST UINT8 Pad2Usb'+name+'Image[]={'+','.join(str(b) for b in blob)+'};')
a.output.write_text('\n'.join(header)+'\n');a.output.with_suffix('.json').write_text(json.dumps(rows,indent=2)+'\n')

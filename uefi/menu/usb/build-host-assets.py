#!/usr/bin/env python3
"""Runs in the pinned offline builder, inside a disposable source volume."""
from pathlib import Path
import json,hashlib
mods=['MdeModulePkg/Bus/Pci/XhciDxe/XhciDxe.inf','MdeModulePkg/Bus/Usb/UsbBusDxe/UsbBusDxe.inf','MdeModulePkg/Bus/Usb/UsbMassStorageDxe/UsbMassStorageDxe.inf']
p=Path('Silicon/Silicium/SiliciumPkg/SiliciumPkg.dsc.inc');s=p.read_text();needle='[Components';i=s.index(needle);e=s.index('\n',i)+1;s=s[:e]+''.join('  '+m+'\n' for m in mods)+s[e:];p.write_text(s)
for m in mods:assert Path(m).exists() or (Path("Mu_Basecore")/m).exists(),m
Path('/out/host-modules.json').write_text(json.dumps(mods,indent=2)+'\n')

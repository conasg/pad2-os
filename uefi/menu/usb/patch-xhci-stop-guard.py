#!/usr/bin/env python3
"""Check host halt before releasing DMA schedules in the exact trace build.
Runs only in an isolated source build; no device access.
"""
import argparse,hashlib,json
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--source',type=Path,required=True);p.add_argument('--report',type=Path,required=True);a=p.parse_args()
b=a.source.read_bytes();assert hashlib.sha256(b).hexdigest()=='61ddbe9cab347240454061202eac91deed577598305033bc0a378f321adb9b89'
s=b.decode();start=s.index('\nXhcDriverBindingStop (');end=s.index('\n}\n',start)+3;part=s[start:end]
before='  XhcHaltHC (Xhc, XHC_GENERIC_TIMEOUT);\n  XhcClearBiosOwnership (Xhc);'
after='''  Status = XhcHaltHC (Xhc, XHC_GENERIC_TIMEOUT);
  Pad2UsbTraceLog (0x20, Status, 0, 0);
  if (EFI_ERROR (Status)) {
    // Keep DMA schedules and the PCI mapping alive until physical reset.
    // Our managed caller treats a failed disconnect as a terminal stop.
    return Status;
  }
  XhcClearBiosOwnership (Xhc);'''
assert part.count(before)==1;part=part.replace(before,after);out=s[:start]+part+s[end:];a.source.write_text(out)
a.report.write_text(json.dumps({'function':'XhcDriverBindingStop','inputSHA256':hashlib.sha256(b).hexdigest(),'outputSHA256':hashlib.sha256(out.encode()).hexdigest(),'before':before,'after':after,'scope':'Only propagate halt failure before schedule/object/PCI release; original stop order and hardware writes unchanged'},indent=2)+'\n')

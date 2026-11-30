#!/usr/bin/env python3
"""Instrument exact generic USB enumeration/command outcomes; no policy changes.
Runs inside the isolated pinned source builder, not on the tablet.
"""
from pathlib import Path
import json,hashlib
root=Path('Mu_Basecore/MdeModulePkg/Bus');shims=Path(__file__).resolve().parent;usb_src=Path('/src/usb');changes=[]
def patch(file,fn,before,after,count=1):
 p=root/file;s=p.read_text();start=s.index('\n'+fn+' (');end=s.index('\n}\n',start)+3;part=s[start:end];assert part.count(before)==count,(file,fn,before,part.count(before));new=part.replace(before,after);s=s[:start]+new+s[end:];p.write_text(s);changes.append({'file':file,'function':fn,'before':before,'after':after})
for directory,main,entry,kind in [('Pci/XhciDxe','Xhci.c','XhcDriverEntryPoint','PAD2_USB_XHC_TRACE_GUID'),('Usb/UsbBusDxe','UsbBus.c','UsbBusDriverEntryPoint','PAD2_USB_BUS_TRACE_GUID')]:
 d=root/directory
 (d/'Pad2UsbTrace.h').write_bytes((usb_src/'Pad2UsbTrace.h').read_bytes())
 (d/'Pad2UsbTrace.c').write_text('#define PAD2_USB_DRIVER_TRACE_GUID '+kind+'\n'+(shims/'usb-enumeration-trace.c').read_text())
 inf=d/('XhciDxe.inf' if main=='Xhci.c' else 'UsbBusDxe.inf');s=inf.read_text();assert '[Sources]' in s;s=s.replace('[Sources]','[Sources]\n  Pad2UsbTrace.c\n  Pad2UsbTrace.h');inf.write_text(s)
 for file in ([main,'XhciSched.c'] if main=='Xhci.c' else [main,'UsbEnumer.c']):
  p=d/file;s=p.read_text();p.write_text('#include "Pad2UsbTrace.h"\n'+s)
 patch(directory+'/'+main,entry,'  return EfiLibInstallDriverBindingComponentName2 (','  EFI_STATUS S=Pad2UsbTracePublish();\n  if(EFI_ERROR(S))return S;\n  S=EfiLibInstallDriverBindingComponentName2 (')
 patch(directory+'/'+main,entry,'           );\n}', '           );\n  if(EFI_ERROR(S))Pad2UsbTraceUnpublish();\n  return S;\n}')
f='Usb/UsbBusDxe/UsbEnumer.c';fn='UsbEnumerateNewDev'
patch(f,fn,'  Parent  = HubIf->Device;', '  Pad2UsbTraceLog(0x100,EFI_SUCCESS,Port,ResetIsNeeded);\n  Parent  = HubIf->Device;')
for stage,call,a,b in [(0x101,'Status = HubApi->ResetPort (HubIf, Port);','Port','0'),(0x102,'Status = HubApi->GetPortStatus (HubIf, Port, &PortState);','EFI_ERROR(Status)?0:PortState.PortStatus','EFI_ERROR(Status)?0:PortState.PortChangeStatus'),(0x103,'Status                = UsbSetAddress (Child, (UINT8)Address);','Address','Child->Speed'),(0x104,'Status = UsbGetMaxPacketSize0 (Child);','Child->MaxPacket0','Child->Speed'),(0x105,'Status = UsbBuildDescTable (Child);','Child->Speed','Child->EnumScript'),(0x106,'Status = UsbSetConfig (Child, Config);','Config','Address'),(0x107,'Status = UsbSelectConfig (Child, Config);','Config','Address')]:
 # First reset only; later reset is separately tagged. GetPortStatus initial
 # assignment appears once; the ON_ERROR assignment has different spacing.
 patch(f,fn,call,call+f'\n  Pad2UsbTraceLog(0x{stage:x},Status,{a},{b});',count=2 if stage==0x101 else 1)
patch(f,fn,'  return OriginalStatus;', '  Pad2UsbTraceLog(0x108,OriginalStatus,Port,RetryCount);\n  return OriginalStatus;')
f='Pci/XhciDxe/XhciSched.c'
patch(f,'XhcCmdTransfer','  Status = EFI_DEVICE_ERROR;', '  Pad2UsbTraceLog(0x200,EFI_SUCCESS,CmdTrb->Type,Timeout);\n  Status = EFI_DEVICE_ERROR;')
patch(f,'XhcCmdTransfer','  *EvtTrb = Urb->EvtTrb;', '  *EvtTrb = Urb->EvtTrb;\n  Pad2UsbTraceLog(0x201,Status,CmdTrb->Type,Urb->Result);')
patch(f,'XhcCmdTransfer','ON_EXIT:\n  return Status;', 'ON_EXIT:\n  if(EFI_ERROR(Status))Pad2UsbTraceLog(0x202,Status,CmdTrb->Type,0);\n  return Status;')
patch(f,'XhcExecTransfer','  return Status;', '  if(CmdTransfer||Urb->Ep.EpAddr==0||EFI_ERROR(Status))\n    Pad2UsbTraceLog(0x210,Status,((UINT64)CmdTransfer<<32)|Urb->Result,((UINT64)SlotId<<32)|Dci);\n  return Status;')
patch(f,'XhcCheckUrbResult','    if ((EvtTrb->Type != TRB_TYPE_COMMAND_COMPLT_EVENT)', '    Pad2UsbTraceLog(0x211,EFI_SUCCESS,((UINT64)EvtTrb->Type<<32)|EvtTrb->Completecode,((UINT64)EvtTrb->TRBPtrHi<<32)|EvtTrb->TRBPtrLo);\n    if ((EvtTrb->Type != TRB_TYPE_COMMAND_COMPLT_EVENT)')
patch(f,'XhcCheckUrbResult','    if (TRBPtr == NULL) {','    if (TRBPtr == NULL) {\n      Pad2UsbTraceLog(0x212,EFI_COMPROMISED_DATA,PhyAddr,0);')
patch(f,'XhcExecTransfer','    if (SlotId == 0) {','    if (SlotId == 0) {\n      Pad2UsbTraceLog(0x215,EFI_DEVICE_ERROR,Urb->Ep.BusAddr,Urb->Ep.EpAddr);')
Path('/out/trace-source-changes.json').write_text(json.dumps(changes,indent=2)+'\n')
Path('/out/trace-source-hashes.json').write_text(json.dumps({str(p):hashlib.sha256(p.read_bytes()).hexdigest() for d in ['Pci/XhciDxe','Usb/UsbBusDxe'] for p in (root/d).glob('*') if p.suffix in ['.c','.h','.inf']},indent=2)+'\n')

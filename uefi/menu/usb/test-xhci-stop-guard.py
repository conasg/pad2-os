"""Compile the actual patched XhcDriverBindingStop body and inject halt failures."""
import argparse,json,subprocess,tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--source',type=Path,required=True);p.add_argument('--headers',type=Path,required=True);p.add_argument('--original-control',action='store_true');a=p.parse_args()
s=a.source.read_text();start=s.index('\nXhcDriverBindingStop (');end=s.index('\n}\n',start)+3;fn='EFI_STATUS\nEFIAPI'+s[start:end]
prefix=r'''
#include <Uefi.h>
#include <Protocol/DriverBinding.h>
#include <Protocol/Usb2HostController.h>
#include <Protocol/PciIo.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
struct Dev {BOOLEAN Enabled;UINT8 SlotId;};
typedef struct {EFI_USB2_HC_PROTOCOL Usb;EFI_PCI_IO_PROTOCOL *PciIo;EFI_EVENT PollTimer,ExitBootServiceEvent;struct Dev UsbDevContext[256];struct {struct {UINT32 Csz;} Data;} HcCParams;VOID *ControllerNameTable;UINT64 OriginalPciAttributes;} USB_XHCI_INSTANCE;
static USB_XHCI_INSTANCE Obj;static EFI_BOOT_SERVICES Bs;static EFI_PCI_IO_PROTOCOL Pci;
static EFI_STATUS HaltStatus,OpenStatus,UninstallStatus;static unsigned Halts,Frees,Schedules,Attrs,Closes,Slots,Clears,Async,Logs;
#define gBS (&Bs)
#define XHC_GENERIC_TIMEOUT 1000
#define XHC_FROM_THIS(P) (&Obj)
static EFI_GUID gEfiUsb2HcProtocolGuid,gEfiPciIoProtocolGuid;
static EFI_STATUS EFIAPI openp(EFI_HANDLE H,EFI_GUID *G,VOID **P,EFI_HANDLE A,EFI_HANDLE C,UINT32 F){(void)H;(void)G;(void)A;(void)C;(void)F;*P=&Obj.Usb;return OpenStatus;}
static EFI_STATUS EFIAPI uninstall(EFI_HANDLE H,EFI_GUID *G,VOID *P){(void)H;(void)G;(void)P;return UninstallStatus;}
static EFI_STATUS EFIAPI timer(EFI_EVENT E,EFI_TIMER_DELAY D,UINT64 T){(void)E;(void)D;(void)T;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI closeevent(EFI_EVENT E){(void)E;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI closep(EFI_HANDLE H,EFI_GUID *G,EFI_HANDLE A,EFI_HANDLE C){(void)H;(void)G;(void)A;(void)C;Closes++;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI attrs(EFI_PCI_IO_PROTOCOL *P,EFI_PCI_IO_PROTOCOL_ATTRIBUTE_OPERATION O,UINT64 A,UINT64 *R){(void)P;(void)O;(void)A;(void)R;Attrs++;return EFI_SUCCESS;}
static EFI_STATUS XhcHaltHC(USB_XHCI_INSTANCE *P,UINT32 T){assert(P==&Obj&&T==1000);Halts++;return HaltStatus;}
static __attribute__((unused)) void Pad2UsbTraceLog(UINT32 Stage,EFI_STATUS S,UINT64 A,UINT64 B){assert(Stage==0x20&&S==HaltStatus&&!A&&!B);Logs++;}
static void XhcDisableSlotCmd(USB_XHCI_INSTANCE *P,UINT8 I){(void)P;assert(I==1||I==255);Slots++;}
#define XhcDisableSlotCmd64 XhcDisableSlotCmd
static void XhcClearBiosOwnership(USB_XHCI_INSTANCE *P){(void)P;Clears++;}
static void XhciDelAllAsyncIntTransfers(USB_XHCI_INSTANCE *P){(void)P;Async++;}
static void XhcFreeSched(USB_XHCI_INSTANCE *P){(void)P;Schedules++;}
static void FreeUnicodeStringTable(VOID *P){(void)P;}
static void FreePool(VOID *P){assert(P==&Obj);Frees++;}
'''
suffix=r'''
int main(void){EFI_DRIVER_BINDING_PROTOCOL Driver={0};unsigned Cases=0;
 EFI_STATUS States[]={EFI_SUCCESS,EFI_TIMEOUT,EFI_DEVICE_ERROR,EFI_ACCESS_DENIED};
 for(unsigned Csz=0;Csz<2;Csz++)for(unsigned Events=0;Events<2;Events++)for(unsigned I=0;I<4;I++){
  memset(&Obj,0,sizeof(Obj));Bs.OpenProtocol=openp;Bs.UninstallProtocolInterface=uninstall;Bs.SetTimer=timer;Bs.CloseEvent=closeevent;Bs.CloseProtocol=closep;Pci.Attributes=attrs;Obj.PciIo=&Pci;
  Obj.PollTimer=Events?(VOID *)1:NULL;Obj.ExitBootServiceEvent=Events?(VOID *)2:NULL;Obj.HcCParams.Data.Csz=Csz;Obj.UsbDevContext[1].Enabled=1;Obj.UsbDevContext[1].SlotId=1;Obj.UsbDevContext[255].Enabled=1;Obj.UsbDevContext[255].SlotId=255;
  HaltStatus=States[I];OpenStatus=UninstallStatus=EFI_SUCCESS;Halts=Frees=Schedules=Attrs=Closes=Slots=Clears=Async=Logs=0;
  EFI_STATUS S=XhcDriverBindingStop(&Driver,(VOID *)3,0,NULL);assert(S==HaltStatus&&Halts==1&&Logs==EXPECTED_LOGS&&Slots==2);
  unsigned Released=HaltStatus==EFI_SUCCESS;assert(Frees==Released&&Schedules==Released&&Attrs==Released&&Closes==Released&&Clears==Released&&Async==Released);Cases++;
 }
 OpenStatus=EFI_NOT_FOUND;Halts=Logs=0;assert(XhcDriverBindingStop(&Driver,(VOID *)3,0,NULL)==EFI_NOT_FOUND&&!Halts&&!Logs);Cases++;
 OpenStatus=EFI_SUCCESS;UninstallStatus=EFI_ACCESS_DENIED;assert(XhcDriverBindingStop(&Driver,(VOID *)3,0,NULL)==EFI_ACCESS_DENIED&&!Halts&&!Logs);Cases++;
 printf("PASS actual xHCI stop body: %u cases; halt errors retain DMA schedules, controller and PCI ownership\n",Cases);
}
'''
with tempfile.TemporaryDirectory() as tmp:
 c=Path(tmp)/'test.c';exe=Path(tmp)/'test';c.write_text('#define EXPECTED_LOGS '+('0' if a.original_control else '1')+'\n'+prefix+fn+suffix)
 subprocess.run(['clang','-std=c11','-fshort-wchar','-fms-extensions','-Wall','-Werror','-fsanitize=address,undefined','-I'+str(a.headers),'-I'+str(a.headers/'X64'),str(c),'-o',str(exe)],check=True)
 r=subprocess.run([str(exe)],capture_output=True,text=True)
 if a.original_control:
  assert r.returncode!=0 and 'S==HaltStatus' in r.stderr.replace(' ',''),r.stderr
  print('PASS negative control: original stop body fails the injected halt-error propagation assertion')
 else:
  print(r.stdout,end='');print(r.stderr,end='');r.check_returncode()

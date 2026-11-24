#ifndef PAD2_USB_PORT_SNAPSHOT_H
#define PAD2_USB_PORT_SNAPSHOT_H
#include <Protocol/Usb2HostController.h>
#include <Protocol/PciIo.h>
/* Observe only. In this exact XhciDxe, GetRootHubPortStatus clears change bits
 * and calls XhcPollPortStatusChange. Never use it for a passive diagnostic.
 * Read bounded xHCI registers via the existing PCI I/O BAR0 read interface. */
#define PAD2_USB_SNAPSHOT_PORTS 8
typedef struct {
 EFI_STATUS HostStatus,BusStatus,CapsStatus,StateStatus,PciStatus,RegisterStatus;
 UINT8 Speed,Ports,Dma64,ReadPorts;
 EFI_USB_HC_STATE State;
 UINT32 Class,Capability,Hcs1,Command,Status,Port[PAD2_USB_SNAPSHOT_PORTS];
 EFI_STATUS PortStatus[PAD2_USB_SNAPSHOT_PORTS];
} PAD2_USB_PORT_SNAPSHOT;
STATIC VOID Pad2UsbPortSnapshot(EFI_BOOT_SERVICES *Bs,EFI_HANDLE Handle,PAD2_USB_PORT_SNAPSHOT *D) {
 *D=(PAD2_USB_PORT_SNAPSHOT){0};
 EFI_GUID HcGuid=EFI_USB2_HC_PROTOCOL_GUID,PciGuid=EFI_PCI_IO_PROTOCOL_GUID;
 EFI_GUID BusGuid={0x240612b7,0xa063,0x11d4,{0x9a,0x3a,0x00,0x90,0x27,0x3f,0xc1,0x4d}};
 D->HostStatus=D->BusStatus=D->CapsStatus=D->StateStatus=D->PciStatus=D->RegisterStatus=EFI_NOT_READY;
 if(!Bs||!Bs->HandleProtocol||!Handle)return;
 EFI_USB2_HC_PROTOCOL *Hc=NULL;VOID *Bus=NULL;EFI_PCI_IO_PROTOCOL *Pci=NULL;
 D->BusStatus=Bs->HandleProtocol(Handle,&BusGuid,&Bus);
 if(D->BusStatus==EFI_SUCCESS&&!Bus)D->BusStatus=EFI_COMPROMISED_DATA;
 D->HostStatus=Bs->HandleProtocol(Handle,&HcGuid,(VOID **)&Hc);
 if(D->HostStatus!=EFI_SUCCESS||!Hc)return;
 if(Hc->GetCapability)D->CapsStatus=Hc->GetCapability(Hc,&D->Speed,&D->Ports,&D->Dma64);
 if(Hc->GetState)D->StateStatus=Hc->GetState(Hc,&D->State);
 D->PciStatus=Bs->HandleProtocol(Handle,&PciGuid,(VOID **)&Pci);
 if(D->PciStatus!=EFI_SUCCESS||!Pci)return;
 if(!Pci->Pci.Read||!Pci->Mem.Read){D->RegisterStatus=EFI_UNSUPPORTED;return;}
 D->RegisterStatus=Pci->Pci.Read(Pci,EfiPciIoWidthUint32,8,1,&D->Class);
 if(D->RegisterStatus!=EFI_SUCCESS)return;
 if((D->Class>>8)!=0x0c0330){D->RegisterStatus=EFI_UNSUPPORTED;return;}
 D->RegisterStatus=Pci->Mem.Read(Pci,EfiPciIoWidthUint32,0,0,1,&D->Capability);
 if(D->RegisterStatus!=EFI_SUCCESS)return;
 UINTN CapLength=D->Capability&0xff;
 if(CapLength<0x20||CapLength>0xf0||(CapLength&3)){D->RegisterStatus=EFI_COMPROMISED_DATA;return;}
 D->RegisterStatus=Pci->Mem.Read(Pci,EfiPciIoWidthUint32,0,4,1,&D->Hcs1);
 if(D->RegisterStatus!=EFI_SUCCESS)return;
 UINTN Ports=D->Hcs1>>24;
 if(!Ports||D->CapsStatus!=EFI_SUCCESS||Ports!=D->Ports){D->RegisterStatus=EFI_COMPROMISED_DATA;return;}
 D->RegisterStatus=Pci->Mem.Read(Pci,EfiPciIoWidthUint32,0,CapLength,1,&D->Command);
 if(D->RegisterStatus!=EFI_SUCCESS)return;
 D->RegisterStatus=Pci->Mem.Read(Pci,EfiPciIoWidthUint32,0,CapLength+4,1,&D->Status);
 if(D->RegisterStatus!=EFI_SUCCESS)return;
 D->ReadPorts=(UINT8)(Ports>PAD2_USB_SNAPSHOT_PORTS?PAD2_USB_SNAPSHOT_PORTS:Ports);
 for(UINTN I=0;I<D->ReadPorts;++I)
  D->PortStatus[I]=Pci->Mem.Read(Pci,EfiPciIoWidthUint32,0,CapLength+0x400+I*0x10,1,&D->Port[I]);
}
#endif

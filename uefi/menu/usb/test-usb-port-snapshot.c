#include <Uefi.h>
#include <Protocol/Usb2HostController.h>
#include <Protocol/PciIo.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
static EFI_BOOT_SERVICES Boot;static EFI_USB2_HC_PROTOCOL Hc;static EFI_PCI_IO_PROTOCOL Pci;
static unsigned Mode,Reads,Ports;static UINT64 LastOffset;
#include "Pad2UsbPortSnapshot.h"
static EFI_STATUS EFIAPI capability(EFI_USB2_HC_PROTOCOL *This,UINT8 *Speed,UINT8 *Count,UINT8 *Dma){assert(This==&Hc);*Speed=3;*Count=Mode==9?16:2;*Dma=1;return Mode==5?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI state(EFI_USB2_HC_PROTOCOL *This,EFI_USB_HC_STATE *State){assert(This==&Hc);*State=EfiUsbHcStateOperational;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI forbidden(EFI_USB2_HC_PROTOCOL *This,UINT8 Port,EFI_USB_PORT_STATUS *Out){(void)This;(void)Port;(void)Out;assert(!"side-effecting root-port status method called");return EFI_ABORTED;}
static EFI_STATUS EFIAPI config(EFI_PCI_IO_PROTOCOL *This,EFI_PCI_IO_PROTOCOL_WIDTH Width,UINT32 Offset,UINTN Count,VOID *Out){assert(This==&Pci&&Width==EfiPciIoWidthUint32&&Offset==8&&Count==1);*(UINT32 *)Out=Mode==3?0x02000000:0x0c033000;return Mode==10?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI memory(EFI_PCI_IO_PROTOCOL *This,EFI_PCI_IO_PROTOCOL_WIDTH Width,UINT8 Bar,UINT64 Offset,UINTN Count,VOID *Out){assert(This==&Pci&&Width==EfiPciIoWidthUint32&&!Bar&&Count==1&&Offset<0x600&&!(Offset&3));Reads++;LastOffset=Offset;
 if(Mode>=11&&Mode<=14&&Reads==Mode-10)return EFI_DEVICE_ERROR;
 UINT32 Value=0;
 if(Offset==0)Value=Mode==4?0:Mode==7?0x41:Mode==8?0xfc:0x01000040;
 else if(Offset==4)Value=(Mode==6?3:Mode==9?16:2)<<24;
 else if(Offset==0x40)Value=1;else if(Offset==0x44)Value=0;
 else {assert(Offset>=0x440&&Offset<=0x4b0&&!((Offset-0x440)%16));Value=0x00020e03;Ports++;if(Mode==15&&Ports==2)return EFI_DEVICE_ERROR;}
 *(UINT32 *)Out=Value;return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI handle(EFI_HANDLE Handle,EFI_GUID *Guid,VOID **Out){assert(Handle==(VOID *)1);*Out=NULL;
 if(Guid->Data1==0x240612b7){if(Mode==1)return EFI_NOT_FOUND;*Out=(VOID *)1;return EFI_SUCCESS;}
 if(Guid->Data1==0x3e745226){if(Mode==16)return EFI_NOT_FOUND;*Out=&Hc;return EFI_SUCCESS;}
 if(Guid->Data1==0x4cf5b200){if(Mode==2)return EFI_NOT_FOUND;*Out=&Pci;return EFI_SUCCESS;}
 assert(0);return EFI_UNSUPPORTED;
}
int main(void){unsigned Cases=0;
 for(Mode=0;Mode<20;++Mode){memset(&Boot,0,sizeof(Boot));memset(&Hc,0,sizeof(Hc));memset(&Pci,0,sizeof(Pci));Boot.HandleProtocol=handle;Hc.GetCapability=capability;Hc.GetState=state;Hc.GetRootHubPortStatus=forbidden;Pci.Pci.Read=config;Pci.Mem.Read=memory;Reads=Ports=0;LastOffset=0;
 if(Mode==17)Hc.GetCapability=NULL;if(Mode==18)Pci.Mem.Read=NULL;if(Mode==19)Hc.GetState=NULL;
 struct {UINT64 Before;PAD2_USB_PORT_SNAPSHOT D;UINT64 After;} Guard={0x123456,{0},0xabcdef};Pad2UsbPortSnapshot(&Boot,(VOID *)1,&Guard.D);PAD2_USB_PORT_SNAPSHOT *D=&Guard.D;
 assert(Guard.Before==0x123456&&Guard.After==0xabcdef);
 if(Mode==0||Mode==1||Mode==9||Mode==15||Mode==19){assert(D->RegisterStatus==EFI_SUCCESS);assert(D->ReadPorts==(Mode==9?8:2));assert(Ports==D->ReadPorts);if(Mode==15)assert(D->PortStatus[1]==EFI_DEVICE_ERROR);else for(unsigned I=0;I<D->ReadPorts;++I)assert(!D->PortStatus[I]&&D->Port[I]==0x20e03);}
 else assert(D->RegisterStatus!=EFI_SUCCESS&&!Ports);
 if(Mode==1)assert(D->BusStatus==EFI_NOT_FOUND);if(Mode==9)assert(Reads==12&&LastOffset==0x4b0);Cases++;
 }
 PAD2_USB_PORT_SNAPSHOT D;Pad2UsbPortSnapshot(NULL,(VOID *)1,&D);assert(D.RegisterStatus==EFI_NOT_READY);Cases++;
 printf("PASS: %u passive USB controller/port bounds/fault/no-root-status cases\n",Cases);
}

#include "Pad2UsbPortSnapshot.h"
#include "Pad2UsbTraceUi.h"
STATIC VOID Pad2UsbExtraDiagnostics(EFI_SYSTEM_TABLE *System) {
 EFI_GUID HcGuid=EFI_USB2_HC_PROTOCOL_GUID;EFI_HANDLE *H=NULL;UINTN N=0;
 EFI_STATUS S=gBS->LocateHandleBuffer(ByProtocol,&HcGuid,NULL,&N,&H);
 if(S!=EFI_SUCCESS)return;
 UINTN Limit=N>4?4:N;
 for(UINTN I=0;I<Limit;++I){
  PAD2_USB_PORT_SNAPSHOT D;Pad2UsbPortSnapshot(gBS,H[I],&D);CHAR16 Text[192];
  System->ConOut->ClearScreen(System->ConOut);System->ConOut->SetCursorPosition(System->ConOut,0,0);
  Pad2Message(L"USB CONTROLLER / PORT SNAPSHOT - NO PORT WRITES\r\n");
  UnicodeSPrint(Text,sizeof(Text),L"Controller %u of %u; bus driver: %r\r\n",(UINT32)I+1,(UINT32)N,D.BusStatus);Pad2Message(Text);
  UnicodeSPrint(Text,sizeof(Text),L"Capability: %r; ports %u; max speed %u; DMA64 %u\r\n",D.CapsStatus,D.Ports,D.Speed,D.Dma64);Pad2Message(Text);
  UnicodeSPrint(Text,sizeof(Text),L"Host state: %r; value %u (0 halt, 1 running, 2 suspend)\r\n",D.StateStatus,(UINT32)D.State);Pad2Message(Text);
  UnicodeSPrint(Text,sizeof(Text),L"PCI: %r; registers: %r; class %08x\r\n",D.PciStatus,D.RegisterStatus,D.Class);Pad2Message(Text);
  UnicodeSPrint(Text,sizeof(Text),L"CAP %08x HCS1 %08x CMD %08x STS %08x\r\n",D.Capability,D.Hcs1,D.Command,D.Status);Pad2Message(Text);
  UnicodeSPrint(Text,sizeof(Text),L"Power started %u; boost request active %u; monitor %r\r\n",mPad2UsbPower.Started,mPad2UsbPower.Powered,mPad2UsbPower.WatchError);Pad2Message(Text);
  if(mPad2UsbPower.PmicBase){UINT64 R[20]={0};
   S=((EFI_STATUS(EFIAPI *)(UINT64 *))(UINTN)(mPad2UsbPower.PmicBase+PAD2_USB_PMIC_DIAGNOSTICS_RVA))(R);
   if(S==EFI_SUCCESS&&R[0]==0x5041443255503033ULL){UnicodeSPrint(Text,sizeof(Text),L"Source known/requested %u/%u; channel flags %x\r\n",(UINT32)R[6],(UINT32)R[7],(UINT32)R[5]);Pad2Message(Text);}
  }
#ifdef PAD2_USB_DMA_IMAGE_BYTES
  {UINT64 R[8]={0};S=Pad2UsbDmaReport(R);
   UnicodeSPrint(Text,sizeof(Text),L"DMA %r; map/unmap %lu/%lu; active %lu; poisoned %lu\r\n",S,R[1],R[2],R[3],R[4]);Pad2Message(Text);
   UnicodeSPrint(Text,sizeof(Text),L"Last DMA %r; operation %lu; bytes %lu\r\n",(EFI_STATUS)R[5],R[6],R[7]);Pad2Message(Text);
  }
#endif
  Pad2Message(L"Port: raw; C connected E enabled P power S speed L link\r\n");
  for(UINTN J=0;J<D.ReadPorts;++J){UINT32 P=D.Port[J];
   if(D.PortStatus[J]!=EFI_SUCCESS)UnicodeSPrint(Text,sizeof(Text),L"Port %u read: %r\r\n",(UINT32)J,D.PortStatus[J]);
   else UnicodeSPrint(Text,sizeof(Text),L"Port %u: %08x; C%u E%u P%u S%u L%u\r\n",(UINT32)J,P,P&1,(P>>1)&1,(P>>9)&1,(P>>10)&15,(P>>5)&15);
   Pad2Message(Text);
  }
  if(D.Ports>D.ReadPorts&&D.RegisterStatus==EFI_SUCCESS)Pad2Message(L"Additional ports omitted by the eight-port diagnostic limit.\r\n");
  if(I+1<Limit){Pad2Message(L"Next controller in fifteen seconds.\r\n");gBS->Stall(15000000);}
 }
 FreePool(H);
 Pad2UsbEnumerationDiagnostics(System);
}

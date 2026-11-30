#include "Pad2UsbTrace.h"
STATIC CONST CHAR16 *Pad2UsbTraceName(UINT32 Stage) {
 switch(Stage){
 case 0x20:return L"Halt before DMA release";
 case 0x100:return L"Begin device";case 0x101:return L"Reset port";case 0x102:return L"Read port speed";
 case 0x103:return L"Set address";case 0x104:return L"Read EP0 size";case 0x105:return L"Read descriptors";
 case 0x106:return L"Set configuration";case 0x107:return L"Create interfaces";case 0x108:return L"Enumeration stopped";
 case 0x200:return L"Begin command";case 0x201:return L"Command completion";case 0x202:return L"Command failed";
 case 0x210:return L"Transfer completion";case 0x211:return L"Event received";case 0x212:return L"Event DMA mapping";case 0x215:return L"Missing device slot";
 default:return L"Unknown trace stage";
 }
}
STATIC VOID Pad2UsbEnumerationDiagnostics(EFI_SYSTEM_TABLE *System) {
 EFI_GUID Guid[]={PAD2_USB_XHC_TRACE_GUID,PAD2_USB_BUS_TRACE_GUID};
 PAD2_USB_TRACE *Trace[2]={NULL,NULL};UINTN Found=0;
 for(UINTN I=0;I<2;++I)if(gBS->LocateProtocol(&Guid[I],NULL,(VOID **)&Trace[I])==EFI_SUCCESS&&Trace[I])Found++;
 if(!Found)return;
 gBS->Stall(15000000); /* Leave passive port page visible first. */
 for(UINTN I=0;I<2;++I){if(!Trace[I])continue;
  PAD2_USB_TRACE_VIEW View;EFI_TPL Old=gBS->RaiseTPL(TPL_NOTIFY);
  EFI_STATUS S=Pad2UsbTraceRead(Trace[I],&View);gBS->RestoreTPL(Old);
  System->ConOut->ClearScreen(System->ConOut);System->ConOut->SetCursorPosition(System->ConOut,0,0);
  Pad2Message(I?L"USB ENUMERATION TRACE - BUS DRIVER\r\n":L"USB ENUMERATION TRACE - XHCI COMMANDS\r\n");
  CHAR16 Text[192];UnicodeSPrint(Text,sizeof(Text),L"Snapshot %r; total %u; recent %u\r\n",S,View.Total,View.Count);Pad2Message(Text);
  if(S==EFI_SUCCESS){
   if(View.FirstError.Sequence){PAD2_USB_TRACE_RECORD *R=&View.FirstError;
    UnicodeSPrint(Text,sizeof(Text),L"First operation error #%u %s: %r\r\n",R->Sequence,Pad2UsbTraceName(R->Stage),R->Status);Pad2Message(Text);
    UnicodeSPrint(Text,sizeof(Text),L"First error data A=%lx B=%lx\r\n",R->A,R->B);Pad2Message(Text);
   }else Pad2Message(L"No failing operation recorded.\r\n");
   for(UINTN J=0;J<View.Count;++J){PAD2_USB_TRACE_RECORD *R=&View.Recent[J];
    UnicodeSPrint(Text,sizeof(Text),L"#%u %s: %r\r\n",R->Sequence,Pad2UsbTraceName(R->Stage),R->Status);Pad2Message(Text);
    UnicodeSPrint(Text,sizeof(Text),L"  A=%lx B=%lx\r\n",R->A,R->B);Pad2Message(Text);
   }
  }
  if(!I&&Trace[1]){Pad2Message(L"Bus trace in twenty seconds.\r\n");gBS->Stall(20000000);}
 }
}

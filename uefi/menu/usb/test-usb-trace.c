#include <Uefi.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "Pad2UsbTrace.h"
int main(void){struct {UINT64 Before;PAD2_USB_TRACE T;UINT64 After;} S={0x123456,{0},0xabcdef};PAD2_USB_TRACE_VIEW V;unsigned Cases=0;
 S.T.Magic=PAD2_USB_TRACE_MAGIC;S.T.Revision=1;S.T.Capacity=128;assert(!Pad2UsbTraceRead(&S.T,&V)&&!V.Count);Cases++;
 for(unsigned I=0;I<512;++I){EFI_STATUS Error=I==5||I==300?EFI_TIMEOUT:EFI_SUCCESS;Pad2UsbTraceStore(&S.T,0x100+I,Error,I,I+1);assert(!Pad2UsbTraceRead(&S.T,&V));assert(V.Total==I+1&&V.Count==(I>=7?8:I+1));assert(V.Recent[V.Count-1].A==I);assert(V.FirstError.Sequence==(I>=5?6:0));assert(S.Before==0x123456&&S.After==0xabcdef);Cases++;}
 S.T.Magic=0;assert(EFI_ERROR(Pad2UsbTraceRead(&S.T,&V)));Cases++;S.T.Magic=PAD2_USB_TRACE_MAGIC;
 S.T.Capacity=MAX_UINT32;assert(EFI_ERROR(Pad2UsbTraceRead(&S.T,&V)));Cases++;S.T.Capacity=128;
 S.T.Revision=2;assert(EFI_ERROR(Pad2UsbTraceRead(&S.T,&V)));Cases++;S.T.Revision=1;
 S.T.Records[511%128].Sequence=1;assert(EFI_ERROR(Pad2UsbTraceRead(&S.T,&V)));Cases++;
 S.T.Total=MAX_UINT32;PAD2_USB_TRACE Saved=S.T;Pad2UsbTraceStore(&S.T,1,EFI_DEVICE_ERROR,1,2);assert(!memcmp(&S.T,&Saved,sizeof(Saved)));Cases++;
 assert(EFI_ERROR(Pad2UsbTraceRead(NULL,&V)));Cases++;
 printf("PASS: %u trace-ring bounds/wrap/sticky-error/ABI/saturation cases\n",Cases);
}

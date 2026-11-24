#ifndef PAD2_USB_TRACE_H
#define PAD2_USB_TRACE_H
#include <Uefi.h>
#define PAD2_USB_TRACE_MAGIC 0x5041443255545231ULL
#define PAD2_USB_TRACE_CAPACITY 128
typedef struct {UINT32 Sequence,Stage;EFI_STATUS Status;UINT64 A,B;} PAD2_USB_TRACE_RECORD;
typedef struct {
 UINT64 Magic;UINT32 Revision,Capacity;volatile UINT32 Total;UINT32 Reserved;
 PAD2_USB_TRACE_RECORD FirstError,Records[PAD2_USB_TRACE_CAPACITY];
} PAD2_USB_TRACE;
#define PAD2_USB_XHC_TRACE_GUID {0x82e8ec24,0xb279,0x4e6b,{0x92,0x20,0x79,0x7f,0x50,0xb2,0x66,0xa1}}
#define PAD2_USB_BUS_TRACE_GUID {0x59d81e8d,0x1ea3,0x49dc,{0xa6,0x82,0x65,0x8e,0x0a,0x35,0x04,0xf2}}
/* Driver callbacks execute on the firmware BSP. Each driver owns its own
 * fixed ring; no allocation, protocol lookup, MMIO, polling or new retry here.
 * Commit Total last. Consumer snapshots at TPL_NOTIFY and checks sequence. */
STATIC inline VOID Pad2UsbTraceStore(PAD2_USB_TRACE *Trace,UINT32 Stage,EFI_STATUS Status,UINT64 A,UINT64 B) {
 UINT32 N=Trace->Total;if(N==MAX_UINT32)return;
 PAD2_USB_TRACE_RECORD R={N+1,Stage,Status,A,B};
 Trace->Records[N%PAD2_USB_TRACE_CAPACITY]=R;
 if(EFI_ERROR(Status)&&!Trace->FirstError.Sequence)Trace->FirstError=R;
 Trace->Total=N+1;
}
typedef struct {UINT32 Total,Count;PAD2_USB_TRACE_RECORD FirstError,Recent[8];} PAD2_USB_TRACE_VIEW;
STATIC inline EFI_STATUS Pad2UsbTraceRead(CONST PAD2_USB_TRACE *Trace,PAD2_USB_TRACE_VIEW *View) {
 *View=(PAD2_USB_TRACE_VIEW){0};
 if(!Trace||Trace->Magic!=PAD2_USB_TRACE_MAGIC||Trace->Revision!=1||Trace->Capacity!=PAD2_USB_TRACE_CAPACITY)return EFI_COMPROMISED_DATA;
 UINT32 N=Trace->Total;View->Total=N;View->FirstError=Trace->FirstError;
 if(View->FirstError.Sequence>N||(View->FirstError.Sequence&&!EFI_ERROR(View->FirstError.Status)))return EFI_COMPROMISED_DATA;
 View->Count=N>8?8:N;UINT32 Start=N-View->Count;
 for(UINT32 I=0;I<View->Count;++I){View->Recent[I]=Trace->Records[(Start+I)%PAD2_USB_TRACE_CAPACITY];if(View->Recent[I].Sequence!=Start+I+1)return EFI_COMPROMISED_DATA;}
 return EFI_SUCCESS;
}
VOID Pad2UsbTraceLog(UINT32 Stage,EFI_STATUS Status,UINT64 A,UINT64 B);
EFI_STATUS Pad2UsbTracePublish(VOID);
VOID Pad2UsbTraceUnpublish(VOID);
#endif

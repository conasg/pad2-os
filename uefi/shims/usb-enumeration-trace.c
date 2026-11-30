#include "Pad2UsbTrace.h"
#include <Library/UefiBootServicesTableLib.h>
#ifndef PAD2_USB_DRIVER_TRACE_GUID
#error Build must select one exact per-driver trace GUID
#endif
STATIC EFI_GUID mTraceGuid=PAD2_USB_DRIVER_TRACE_GUID;
STATIC EFI_HANDLE mTraceHandle;
STATIC PAD2_USB_TRACE mTrace={PAD2_USB_TRACE_MAGIC,1,PAD2_USB_TRACE_CAPACITY,0,0,{0},{{0}}};
VOID Pad2UsbTraceLog(UINT32 Stage,EFI_STATUS Status,UINT64 A,UINT64 B){Pad2UsbTraceStore(&mTrace,Stage,Status,A,B);}
EFI_STATUS Pad2UsbTracePublish(VOID){
 VOID *Existing=NULL;EFI_STATUS S=gBS->LocateProtocol(&mTraceGuid,NULL,&Existing);
 if(S!=EFI_NOT_FOUND||Existing)return EFI_ALREADY_STARTED;
 return gBS->InstallProtocolInterface(&mTraceHandle,&mTraceGuid,EFI_NATIVE_INTERFACE,&mTrace);
}
VOID Pad2UsbTraceUnpublish(VOID){
 if(mTraceHandle)gBS->UninstallProtocolInterface(mTraceHandle,&mTraceGuid,&mTrace);
}

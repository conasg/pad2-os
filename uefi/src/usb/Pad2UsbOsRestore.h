/* Include after the qualified Pad2OsByte.h adapter. Use a FRESH context: its
 * resolver was originally single-use and must not inherit cached image bases. */
#include "Pad2UsbOsRestorePolicy.h"
STATIC EFI_STATUS Pad2UsbOsWriteOne(VOID *Context) {
 PAD2_OS_BYTE *C=Context;
 if(!C->P||!C->T||C->Slave!=0||C->Address!=0x7f5e)return EFI_ACCESS_DENIED;
 UINT8 One=1;
 UINT32 R=((UINT32(EFIAPI *)(VOID *,UINT32,UINT32,UINT32,UINT32,UINT8 *,UINT32))(UINTN)C->Spmi[2])
  (C->Spmi,0,0,1,0x7f5e,&One,1);
 return R?EFI_DEVICE_ERROR:EFI_SUCCESS;
}
STATIC EFI_STATUS Pad2UsbRestoreOs(UINT64 *Sdam,UINT64 *Charger,BOOLEAN Owned,BOOLEAN Stopped,UINTN *Step) {
 PAD2_OS_BYTE Fresh={0};Fresh.Sdam=Sdam;Fresh.Charger=Charger;
 PAD2_USB_OS_RESTORE_OPS Ops={&Fresh,Pad2OsResolve,Pad2OsNative,Pad2OsDirect,Pad2UsbOsWriteOne};
 return Pad2UsbRestoreOsByte(&Ops,Owned,Stopped,Step);
}

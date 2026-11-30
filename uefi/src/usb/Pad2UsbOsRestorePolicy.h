#ifndef PAD2_USB_OS_RESTORE_POLICY_H
#define PAD2_USB_OS_RESTORE_POLICY_H
/* One-way cleanup of a transition owned by this boot, after checked ADSP stop.
 * Read both interfaces before considering any write, and after the sole write.
 * Never retry a failed write, restore unowned state or alter other bits. */
typedef struct {
 VOID *Context;
 EFI_STATUS (*Resolve)(VOID *);
 EFI_STATUS (*ReadNative)(VOID *,UINT8 *);
 EFI_STATUS (*ReadDirect)(VOID *,UINT8 *,UINT32 *);
 EFI_STATUS (*WriteOne)(VOID *);
} PAD2_USB_OS_RESTORE_OPS;
STATIC EFI_STATUS Pad2UsbRestoreOsByte(PAD2_USB_OS_RESTORE_OPS *O,BOOLEAN Owned,BOOLEAN Stopped,UINTN *Step) {
 UINT8 N=0xff,D=0xff;UINT32 Bytes=0;EFI_STATUS S;
 *Step=1;if(!Owned||!Stopped)return EFI_ACCESS_DENIED;
 S=O->Resolve(O->Context);if(S!=EFI_SUCCESS)return S;
 *Step=2;S=O->ReadNative(O->Context,&N);if(S!=EFI_SUCCESS)return S;
 if(N>1)return EFI_COMPROMISED_DATA;
 *Step=3;S=O->ReadDirect(O->Context,&D,&Bytes);if(S!=EFI_SUCCESS)return S;
 if(Bytes!=1||D!=N)return EFI_COMPROMISED_DATA;
 if(N==1){*Step=7;return EFI_SUCCESS;} /* independently confirmed already safe */
 *Step=4;S=O->WriteOne(O->Context);if(S!=EFI_SUCCESS)return S;
 *Step=5;N=0xff;S=O->ReadNative(O->Context,&N);if(S!=EFI_SUCCESS)return S;
 if(N!=1)return EFI_DEVICE_ERROR;
 *Step=6;D=0xff;Bytes=0;S=O->ReadDirect(O->Context,&D,&Bytes);if(S!=EFI_SUCCESS)return S;
 if(Bytes!=1||D!=1)return EFI_DEVICE_ERROR;
 *Step=7;return EFI_SUCCESS;
}
#endif

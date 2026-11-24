/* Single purpose transition: exact 01 -> 00; no retry or recovery write.
 * Resolve must validate image identities, mapping and transport beforehand. */
typedef struct {
 VOID *Context;
 EFI_STATUS (*Resolve)(VOID *);
 EFI_STATUS (*ReadNative)(VOID *,UINT8 *);
 EFI_STATUS (*ReadDirect)(VOID *,UINT8 *,UINT32 *);
 EFI_STATUS (*WriteZero)(VOID *);
} PAD2_OS_BYTE_OPS;
STATIC EFI_STATUS Pad2OsByteTransition(PAD2_OS_BYTE_OPS *O,UINTN *Step) {
 UINT8 N=0xff,D=0xff;UINT32 Bytes=0;EFI_STATUS S;
 *Step=1;S=O->Resolve(O->Context);if(S!=EFI_SUCCESS)return S;
 *Step=2;S=O->ReadNative(O->Context,&N);if(S!=EFI_SUCCESS)return S;
 if(N!=1)return EFI_ACCESS_DENIED;
 *Step=3;S=O->ReadDirect(O->Context,&D,&Bytes);if(S!=EFI_SUCCESS)return S;
 if(Bytes!=1||D!=N)return EFI_COMPROMISED_DATA;
 *Step=4;S=O->WriteZero(O->Context);if(S!=EFI_SUCCESS)return S;
 *Step=5;N=0xff;S=O->ReadNative(O->Context,&N);if(S!=EFI_SUCCESS)return S;
 if(N!=0)return EFI_DEVICE_ERROR;
 *Step=6;D=0xff;Bytes=0;S=O->ReadDirect(O->Context,&D,&Bytes);if(S!=EFI_SUCCESS)return S;
 if(Bytes!=1||D!=0)return EFI_DEVICE_ERROR;
 *Step=7;return EFI_SUCCESS;
}

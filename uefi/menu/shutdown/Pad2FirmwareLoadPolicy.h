/* Terminal ordered transition. Every callback must finish or fail; never retry
 * loading or enter an OS after a PMIC transition / partial firmware start. */
typedef struct {
 VOID *Context;
 EFI_STATUS (*ReadOs)(VOID *,UINT8 *);
 EFI_STATUS (*SetOs)(VOID *,UINT32);
 EFI_STATUS (*Load)(VOID *,UINTN);
 EFI_STATUS (*Connect)(VOID *);
 VOID (*Progress)(VOID *,UINTN);
} PAD2_FW_LOAD_OPS;
#ifndef PAD2_OS_BYTE_LOAD
STATIC EFI_STATUS Pad2FwRunLoad(PAD2_FW_LOAD_OPS *Ops,UINTN *Step) {
 UINT8 Os=0xff;EFI_STATUS S;*Step=1;Ops->Progress(Ops->Context,*Step);
 S=Ops->ReadOs(Ops->Context,&Os);if(S!=EFI_SUCCESS)return S;
 if(Os!=1)return EFI_ACCESS_DENIED;
 *Step=2;Ops->Progress(Ops->Context,*Step);
 S=Ops->SetOs(Ops->Context,0);if(S!=EFI_SUCCESS)return S;
 *Step=3;Ops->Progress(Ops->Context,*Step);
 S=Ops->ReadOs(Ops->Context,&Os);if(S!=EFI_SUCCESS)return S;
 if(Os!=0)return EFI_DEVICE_ERROR;
 *Step=4;Ops->Progress(Ops->Context,*Step);
 S=Ops->Load(Ops->Context,0);if(S!=EFI_SUCCESS)return S;
 *Step=5;Ops->Progress(Ops->Context,*Step);
 S=Ops->Load(Ops->Context,1);if(S!=EFI_SUCCESS)return S;
 *Step=6;Ops->Progress(Ops->Context,*Step);
 S=Ops->Connect(Ops->Context);if(S!=EFI_SUCCESS)return S;
 *Step=7;return EFI_SUCCESS;
}

#endif

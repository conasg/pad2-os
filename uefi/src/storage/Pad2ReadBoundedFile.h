/* Read only an exact, caller-bounded length. Never trusts a file's claimed
 * allocation size. Output remains NULL on all failures, including Close(). */
STATIC EFI_STATUS Pad2ReadBoundedFile(EFI_FILE_PROTOCOL *Root,CHAR16 *Name,
  UINTN Bytes,VOID **Output) {
  EFI_FILE_PROTOCOL *File=NULL;
  VOID *Data=NULL;
  EFI_STATUS Status,CloseStatus;
  UINTN Offset=0;
  if(Output==NULL)return EFI_INVALID_PARAMETER;
  *Output=NULL;
  if(Root==NULL || Name==NULL || Bytes==0 || Bytes>0x8000000)
    return EFI_INVALID_PARAMETER;
  Status=Root->Open(Root,&File,Name,EFI_FILE_MODE_READ,0);
  if(EFI_ERROR(Status))return Status;
  Status=gBS->AllocatePool(EfiBootServicesData,Bytes,&Data);
  if(EFI_ERROR(Status))goto Done;
  while(Offset<Bytes) {
    UINTN Wanted=Bytes-Offset;
    if(Wanted>65536)Wanted=65536;
    UINTN Got=Wanted;
    Status=File->Read(File,&Got,(UINT8 *)Data+Offset);
    if(EFI_ERROR(Status))goto Done;
    if(Got!=Wanted){Status=EFI_COMPROMISED_DATA;goto Done;}
    Offset+=Got;
  }
  UINT8 Extra;UINTN Got=1;
  Status=File->Read(File,&Got,&Extra);
  if(!EFI_ERROR(Status) && Got!=0)Status=EFI_COMPROMISED_DATA;
Done:
  CloseStatus=File->Close(File);
  if(!EFI_ERROR(Status))Status=CloseStatus;
  if(EFI_ERROR(Status)){if(Data)gBS->FreePool(Data);}
  else *Output=Data;
  return Status;
}

/* First file-boot qualification: compare every file against qualified in-RAM
 * reference bytes. These references are not a fallback. All missing, extra,
 * short or changed file data stops the test before kernel execution.
 */
STATIC EFI_STATUS Pad2ReadLinuxFile(EFI_FILE_PROTOCOL *Root,CHAR16 *Name,
  CONST VOID *Expected,UINTN ExpectedBytes,VOID **Output) {
  EFI_FILE_PROTOCOL *File=NULL;
  VOID *Data=NULL;
  EFI_STATUS Status;
  UINTN Offset=0;
  *Output=NULL;
  if(Expected==NULL || ExpectedBytes==0 || ExpectedBytes>0x5000000)return EFI_INVALID_PARAMETER;
  Status=Root->Open(Root,&File,Name,EFI_FILE_MODE_READ,0);
  if(EFI_ERROR(Status))return Status;
  Status=gBS->AllocatePool(EfiBootServicesData,ExpectedBytes,&Data);
  if(EFI_ERROR(Status))goto Done;
  while(Offset<ExpectedBytes) {
    UINTN Wanted=ExpectedBytes-Offset;
    if(Wanted>65536)Wanted=65536;
    UINTN Got=Wanted;
    Status=File->Read(File,&Got,(UINT8 *)Data+Offset);
    if(EFI_ERROR(Status))goto Done;
    if(Got!=Wanted || CompareMem((UINT8 *)Data+Offset,(CONST UINT8 *)Expected+Offset,Got)!=0) {
      Status=EFI_COMPROMISED_DATA;goto Done;
    }
    Offset+=Got;
  }
  UINT8 Extra;UINTN Got=1;
  Status=File->Read(File,&Got,&Extra);
  if(EFI_ERROR(Status))goto Done;
  if(Got!=0) {Status=EFI_COMPROMISED_DATA;goto Done;}
  *Output=Data;Data=NULL;
Done:
  if(Data)gBS->FreePool(Data);
  File->Close(File);
  return Status;
}

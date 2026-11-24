/* Native VCS35a0/3664: protocol first, GUID-HOB pointer fallback.
 * HOB bytes and service pointers originate in trusted platform firmware. */
STATIC EFI_STATUS Pad2NativeHobService(CONST UINT8 *Hob,UINTN Bytes,UINT64 **Service) {
 CONST EFI_GUID Guid={0x8ec2bd8d,0x56d7,0x49ef,{0x87,0x96,0x63,0x17,0x78,0xf8,0xeb,0xf8}};
 *Service=NULL;
 for(UINTN At=0;At<Bytes;){
  if(Bytes-At<8)return EFI_COMPROMISED_DATA;
  UINT16 Type,Len;CopyMem(&Type,Hob+At,2);CopyMem(&Len,Hob+At+2,2);
  if(Len<8 || (Len&7) || Len>Bytes-At)return EFI_COMPROMISED_DATA;
  if(Type==0xffff)return *Service?EFI_SUCCESS:EFI_NOT_FOUND;
  if(Type==4){
   if(Len<24)return EFI_COMPROMISED_DATA;
   if(!CompareMem(Hob+At+8,&Guid,16)){
    if(Len<32)return EFI_COMPROMISED_DATA;
    UINT64 P;CopyMem(&P,Hob+At+24,8);
    if(!P || (P&7))return EFI_COMPROMISED_DATA;
    if(!*Service)*Service=(UINT64 *)(UINTN)P;
   }
  }
  At+=Len;
 }
 return EFI_COMPROMISED_DATA;
}
/* Current DXE pool location, independent of stale PHIT physical addresses. */
STATIC EFI_STATUS Pad2HobMappedBytes(CONST UINT8 *Hob,UINTN *Bytes) {
 UINTN Size=0,Key=0,Stride=0;UINT32 Version=0;
 EFI_STATUS S=gBS->GetMemoryMap(&Size,NULL,&Key,&Stride,&Version);
 if(S!=EFI_BUFFER_TOO_SMALL||!Size)return EFI_NOT_READY;
 for(UINTN Attempt=0;Attempt<3;++Attempt){
  if(Size>0x1000000-sizeof(EFI_MEMORY_DESCRIPTOR)*32)return EFI_BAD_BUFFER_SIZE;
  UINTN Capacity=Size+sizeof(EFI_MEMORY_DESCRIPTOR)*32;
  EFI_MEMORY_DESCRIPTOR *Map=NULL;
  S=gBS->AllocatePool(EfiBootServicesData,Capacity,(VOID **)&Map);
  if(S!=EFI_SUCCESS||!Map)return EFI_OUT_OF_RESOURCES;
  Size=Capacity;S=gBS->GetMemoryMap(&Size,Map,&Key,&Stride,&Version);
  if(S==EFI_BUFFER_TOO_SMALL){FreePool(Map);continue;}
  if(S!=EFI_SUCCESS){FreePool(Map);return S;}
  if(Size>Capacity||Stride<sizeof(EFI_MEMORY_DESCRIPTOR)||Size%Stride){FreePool(Map);return EFI_COMPROMISED_DATA;}
  UINT64 Start=(UINT64)(UINTN)Hob;*Bytes=0;
  for(UINTN At=0;At<Size;At+=Stride){
   EFI_MEMORY_DESCRIPTOR *D=(VOID *)((UINT8 *)Map+At);
   if(D->Type!=EfiBootServicesData&&D->Type!=EfiLoaderData&&D->Type!=EfiRuntimeServicesData)continue;
   if(D->Attribute&EFI_MEMORY_RP)continue;
   if(!D->NumberOfPages||D->NumberOfPages>(MAX_UINT64-D->PhysicalStart)/4096)continue;
   UINT64 End=D->PhysicalStart+D->NumberOfPages*4096;
   if(Start>=D->PhysicalStart&&Start<End){
    UINT64 Remaining=End-Start;
    *Bytes=(UINTN)(Remaining>0x1000000?0x1000000:Remaining);break;
   }
  }
  FreePool(Map);return *Bytes>=56?EFI_SUCCESS:EFI_NOT_FOUND;
 }
 return EFI_NOT_READY;
}
STATIC VOID Pad2CheckNativeService(VOID) {
 EFI_GUID Guid={0xb5062be7,0x170b,0x4a32,{0xbe,0x21,0x68,0x92,0x62,0xff,0x43,0x99}};
 EFI_GUID HobGuid={0x7739f24c,0x93d7,0x11d4,{0x9a,0x3a,0x00,0x90,0x27,0x3f,0xc1,0x4d}};
 UINT64 *Service=NULL;EFI_STATUS S=gBS->LocateProtocol(&Guid,NULL,(VOID **)&Service);
 if(S!=EFI_SUCCESS || !Service){
  /* Native helper retains a nonnull interface even if LocateProtocol fails.
   * Reject that inconsistent response rather than silently choose another source. */
  if(Service)Pad2Stop(L"Inconsistent native service response",EFI_COMPROMISED_DATA);
  CONST UINT8 *Hob=NULL;
  for(UINTN I=0;I<gST->NumberOfTableEntries;++I)
   if(!CompareMem(&gST->ConfigurationTable[I].VendorGuid,&HobGuid,16))Hob=gST->ConfigurationTable[I].VendorTable;
  if(!Hob)Pad2Stop(L"Native service protocol and handoff table absent",EFI_NOT_FOUND);
  UINTN Bytes=0;
  S=Pad2HobMappedBytes(Hob,&Bytes);
  if(S!=EFI_SUCCESS)Pad2Stop(L"Firmware handoff current memory bounds",S);
  UINT16 Type,Len;CopyMem(&Type,Hob,2);CopyMem(&Len,Hob+2,2);
  if(Type!=1||Len!=56)Pad2Stop(L"Invalid firmware handoff header",EFI_COMPROMISED_DATA);
  S=Pad2NativeHobService(Hob,Bytes,&Service);
  if(S!=EFI_SUCCESS)Pad2Stop(L"Native service handoff fallback",S);
  Pad2Message(L"Native service found through firmware handoff.\r\n");
 }else Pad2Message(L"Native service found through protocol.\r\n");
 /* VCS36d4 caches service[9];36bc calls that subtable's slot4. */
 if(!Service[9] || (Service[9]&7) || !((UINT64 *)(UINTN)Service[9])[4])
  Pad2Stop(L"Native service required method unavailable",EFI_UNSUPPORTED);
}

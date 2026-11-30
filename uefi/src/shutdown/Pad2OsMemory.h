#ifndef PAD2_OS_MEMORY_H
#define PAD2_OS_MEMORY_H
/* Validate a complete object in the current map, without HOB-specific limits.
 * Code memory is permitted only for caller-pinned static image records. */
STATIC EFI_STATUS Pad2OsRange(CONST VOID *Pointer,UINTN Need,UINTN Align,BOOLEAN ImageRecord) {
 UINT64 Start=(UINTN)Pointer;
 if(!Start||!Need||!Align||(Align&(Align-1))||(Start&(Align-1))||Need>MAX_UINT64-Start)return EFI_COMPROMISED_DATA;
 UINTN Size=0,Key=0,Stride=0;UINT32 Version=0;
 EFI_STATUS S=gBS->GetMemoryMap(&Size,NULL,&Key,&Stride,&Version);
 if(S!=EFI_BUFFER_TOO_SMALL||!Size)return EFI_NOT_READY;
 for(UINTN Attempt=0;Attempt<3;++Attempt){
  if(Size>0x1000000-sizeof(EFI_MEMORY_DESCRIPTOR)*32)return EFI_BAD_BUFFER_SIZE;
  UINTN Capacity=Size+sizeof(EFI_MEMORY_DESCRIPTOR)*32;EFI_MEMORY_DESCRIPTOR *Map=NULL;
  S=gBS->AllocatePool(EfiBootServicesData,Capacity,(VOID **)&Map);
  if(S!=EFI_SUCCESS||!Map)return EFI_OUT_OF_RESOURCES;
  Size=Capacity;S=gBS->GetMemoryMap(&Size,Map,&Key,&Stride,&Version);
  if(S==EFI_BUFFER_TOO_SMALL){FreePool(Map);continue;}
  if(S!=EFI_SUCCESS){FreePool(Map);return S;}
  if(Size>Capacity||Stride<sizeof(*Map)||Size%Stride){FreePool(Map);return EFI_COMPROMISED_DATA;}
  S=EFI_NOT_FOUND;
  for(UINTN At=0;At<Size;At+=Stride){EFI_MEMORY_DESCRIPTOR *D=(VOID *)((UINT8 *)Map+At);
   BOOLEAN Data=D->Type==EfiLoaderData||D->Type==EfiBootServicesData||D->Type==EfiRuntimeServicesData;
   BOOLEAN Code=ImageRecord&&(D->Type==EfiBootServicesCode||D->Type==EfiRuntimeServicesCode);
   if((!Data&&!Code)||(D->Attribute&EFI_MEMORY_RP)||!D->NumberOfPages||D->NumberOfPages>(MAX_UINT64-D->PhysicalStart)/4096)continue;
   UINT64 End=D->PhysicalStart+D->NumberOfPages*4096;
   if(Start>=D->PhysicalStart&&Start<End&&Need<=End-Start){S=EFI_SUCCESS;break;}
  }
  FreePool(Map);return S;
 }
 return EFI_NOT_READY;
}

#endif

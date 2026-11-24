/* Deliberately a protocol-observing EFI app, NOT a Linux kernel. Major image
 * version 1 satisfies systemd's initrd-protocol capability check for this test. */
#include "Contract.h"
EFI_STATUS EFIAPI EfiMain(EFI_HANDLE image,EFI_SYSTEM_TABLE *system){
 EFI_BOOT_SERVICES *bs=system->BootServices;EFI_GUID guid=VM_CONTEXT_GUID;VM_CONTEXT *c=NULL;
 if(bs->LocateProtocol(&guid,NULL,(VOID **)&c)!=EFI_SUCCESS||!c||c->Magic!=0x50414432554b4931)return EFI_ABORTED;
 c->ChildSeen++;VOID *dt=VmFdt(system);c->FdtMatched=dt&&VmEqual(dt,c->ExpectedFdt,c->ExpectedFdtBytes);
 if(!c->FdtMatched){VmUart("PAD2 UKI CHILD REFUSED WRONG DEVICE TREE\r\n");return EFI_COMPROMISED_DATA;}
 EFI_LOADED_IMAGE_PROTOCOL *loaded=NULL;EFI_GUID lg=EFI_LOADED_IMAGE_PROTOCOL_GUID;
 if(bs->HandleProtocol(image,&lg,(VOID **)&loaded)!=EFI_SUCCESS||!loaded)return EFI_ABORTED;
 c->CommandMatched=loaded->LoadOptions&&loaded->LoadOptionsSize==sizeof(VmCommand)&&VmEqual(loaded->LoadOptions,VmCommand,sizeof(VmCommand));
 EFI_DEVICE_PATH_PROTOCOL *path=(VOID *)&VmInitrdPath;EFI_HANDLE handle=NULL;EFI_LOAD_FILE2_PROTOCOL *lf=NULL;
 if(bs->LocateDevicePath(&VmLoadFileGuid,&path,&handle)!=EFI_SUCCESS||bs->HandleProtocol(handle,&VmLoadFileGuid,(VOID **)&lf)!=EFI_SUCCESS)return EFI_NOT_FOUND;
 UINTN size=0;EFI_STATUS s=lf->LoadFile(lf,path,FALSE,&size,NULL);
 if(s!=EFI_BUFFER_TOO_SMALL||size<64||size>65536)return EFI_BAD_BUFFER_SIZE;
 UINT8 *data=NULL;if(bs->AllocatePool(EfiLoaderData,size,(VOID **)&data)!=EFI_SUCCESS)return EFI_OUT_OF_RESOURCES;
 s=lf->LoadFile(lf,path,FALSE,&size,data);c->InitrdMatched=s==EFI_SUCCESS;
 for(UINTN i=0;i<64&&c->InitrdMatched;i++)if(data[i]!=(UINT8)(i^0xa5))c->InitrdMatched=FALSE;
 bs->FreePool(data);
 if(!c->CommandMatched||!c->InitrdMatched)return EFI_COMPROMISED_DATA;
 VmUart("PAD2 UKI CHILD DTB CMDLINE INITRD PASS\r\n");
 if(c->Scenario!=1)return EFI_SUCCESS;
 UINTN bytes=0,key=0,stride=0;UINT32 version=0;EFI_MEMORY_DESCRIPTOR *map=NULL;
 s=bs->GetMemoryMap(&bytes,NULL,&key,&stride,&version);if(s!=EFI_BUFFER_TOO_SMALL)return EFI_ABORTED;
 bytes+=32*stride;UINTN capacity=bytes;s=bs->AllocatePool(EfiLoaderData,capacity,(VOID **)&map);if(EFI_ERROR(s))return s;
 s=bs->GetMemoryMap(&bytes,map,&key,&stride,&version);if(EFI_ERROR(s))return s;
 s=bs->ExitBootServices(image,key);if(s!=EFI_INVALID_PARAMETER||c->CleanupCount!=1)return EFI_ABORTED;
 VmUart("PAD2 UKI FIRST EXIT RETRY OBSERVED\r\n");bytes=capacity;
 s=bs->GetMemoryMap(&bytes,map,&key,&stride,&version);if(EFI_ERROR(s))return s;
 s=bs->ExitBootServices(image,key);if(EFI_ERROR(s))return s;
 VmUart("PAD2 UKI EXIT RETRY PASS\r\n");VmExit(0);return EFI_SUCCESS;
}

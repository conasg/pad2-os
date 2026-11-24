#include "Contract.h"
#include <Protocol/SimpleFileSystem.h>
#include "Fixture.h"
#ifndef FAIL_CLOSED
#define FAIL_CLOSED 0
#endif
static EFI_BOOT_SERVICES *gBS;static EFI_SYSTEM_TABLE *gST;static VM_CONTEXT Context;
static EFI_INSTALL_CONFIGURATION_TABLE OriginalInstall;
static VOID Pad2Stop(CHAR16 *message,EFI_STATUS status){(VOID)message;(VOID)status;VmUart("PAD2 UKI VM FAIL TERMINAL\r\n");VmExit(1);}
#include "../../usb/Pad2UsbHandoff.h"
static EFI_STATUS EFIAPI Cleanup(VOID *opaque){
 (VOID)opaque;Context.CleanupCount++;EFI_TPL old=gBS->RaiseTPL(TPL_NOTIFY);gBS->RestoreTPL(old);
 if(old!=TPL_APPLICATION||Context.CleanupCount!=1)return EFI_ACCESS_DENIED;
 VOID *p=NULL;EFI_STATUS s=gBS->AllocatePool(EfiBootServicesData,4096,&p);if(!EFI_ERROR(s))gBS->FreePool(p);
 VmUart("PAD2 UKI APPLICATION TPL CLEANUP PASS\r\n");return s;
}
static EFI_STATUS EFIAPI Install(EFI_GUID *guid,VOID *table){
 EFI_GUID f=FDT_TABLE_GUID;
 if(Context.Scenario==2&&table&&VmEqual(guid,&f,sizeof(f))&&!Context.InstallFailures){Context.InstallFailures++;return EFI_DEVICE_ERROR;}
 return OriginalInstall(guid,table);
}
static EFI_STATUS EFIAPI DummyLoad(EFI_LOAD_FILE2_PROTOCOL *self,EFI_DEVICE_PATH_PROTOCOL *path,BOOLEAN policy,UINTN *size,VOID *buffer){(VOID)self;(VOID)path;(VOID)policy;(VOID)size;(VOID)buffer;return EFI_NOT_FOUND;}
static EFI_LOAD_FILE2_PROTOCOL Dummy={DummyLoad};
static EFI_STATUS EFIAPI Fixup(VM_DT_FIXUP *self,VOID *fdt,UINTN *size,UINT32 flags){
 (VOID)self;Context.FixupCalls++;
 if(flags!=3||!size||*size<sizeof(ExpectedFdt)||!fdt||!VmEqual(fdt,ExpectedFdt,sizeof(ExpectedFdt)))return EFI_COMPROMISED_DATA;
 if(Context.Scenario==4)return EFI_DEVICE_ERROR;
 if(Context.Scenario==6&&Context.FixupCalls==1){*size=8192;return EFI_BUFFER_TOO_SMALL;}
 if(Context.Scenario==6&&*size<8192)return EFI_BAD_BUFFER_SIZE;
 return EFI_SUCCESS;
}
static VM_DT_FIXUP FixupProtocol={0x10000,Fixup};
static BOOLEAN HasInitrd(VOID){EFI_DEVICE_PATH_PROTOCOL *p=(VOID *)&VmInitrdPath;EFI_HANDLE h=NULL;return gBS->LocateDevicePath(&VmLoadFileGuid,&p,&h)==EFI_SUCCESS;}
static VOID Finish(BOOLEAN pass){VmUart(pass?"PAD2 UKI VM SCENARIO PASS\r\n":"PAD2 UKI VM SCENARIO FAIL\r\n");VmExit(pass?0:1);}
EFI_STATUS EFIAPI EfiMain(EFI_HANDLE image,EFI_SYSTEM_TABLE *system){
 gST=system;gBS=system->BootServices;Context.Magic=0x50414432554b4931;Context.Scenario=SCENARIO;
 Context.ExpectedFdt=ExpectedFdt;Context.ExpectedFdtBytes=sizeof(ExpectedFdt);VOID *oldFdt=VmFdt(system);
 EFI_GUID contextGuid=VM_CONTEXT_GUID;EFI_HANDLE h=NULL;
 if(gBS->InstallMultipleProtocolInterfaces(&h,&contextGuid,&Context,NULL)!=EFI_SUCCESS||HasInitrd())Finish(FALSE);
 EFI_GUID loadedGuid=EFI_LOADED_IMAGE_PROTOCOL_GUID,dpGuid=EFI_DEVICE_PATH_PROTOCOL_GUID;EFI_LOADED_IMAGE_PROTOCOL *loaded=NULL;EFI_DEVICE_PATH_PROTOCOL *dp=NULL;
 if(gBS->HandleProtocol(image,&loadedGuid,(VOID **)&loaded)!=EFI_SUCCESS||gBS->HandleProtocol(loaded->DeviceHandle,&dpGuid,(VOID **)&dp)!=EFI_SUCCESS)Finish(FALSE);
 UINTN n=0;UINT8 *raw=(VOID *)dp;for(;;){UINTN size=raw[n+2]|((UINTN)raw[n+3]<<8);if(size<4||n+size>4096)Finish(FALSE);if(raw[n]==0x7f&&raw[n+1]==0xff)break;n+=size;}
 CONST CHAR16 name[]=L"\\EFI\\PAD2\\FIXTURE.EFI";UINTN node=4+sizeof(name);UINT8 *path=NULL;
 if(gBS->AllocatePool(EfiBootServicesData,n+node+4,(VOID **)&path)!=EFI_SUCCESS)Finish(FALSE);
 for(UINTN i=0;i<n;i++)path[i]=raw[i];path[n]=4;path[n+1]=4;path[n+2]=(UINT8)node;path[n+3]=(UINT8)(node>>8);
 for(UINTN i=0;i<sizeof(name);i++)path[n+4+i]=((CONST UINT8 *)name)[i];path[n+node]=0x7f;path[n+node+1]=0xff;path[n+node+2]=4;path[n+node+3]=0;
 EFI_HANDLE child=NULL;EFI_STATUS s=gBS->LoadImage(FALSE,image,(VOID *)path,NULL,0,&child);gBS->FreePool(path);if(EFI_ERROR(s))Finish(FALSE);
 EFI_HANDLE dummyHandle=NULL;
 if(SCENARIO==3&&gBS->InstallMultipleProtocolInterfaces(&dummyHandle,&dpGuid,&VmInitrdPath,&VmLoadFileGuid,&Dummy,NULL)!=EFI_SUCCESS)Finish(FALSE);
 EFI_HANDLE fixupHandle=NULL;EFI_GUID fixupGuid=VM_DT_FIXUP_GUID;
 if(SCENARIO>=4&&gBS->InstallMultipleProtocolInterfaces(&fixupHandle,&fixupGuid,&FixupProtocol,NULL)!=EFI_SUCCESS)Finish(FALSE);
 if(SCENARIO==1&&Pad2UsbArmHandoff(Cleanup,NULL)!=EFI_SUCCESS)Finish(FALSE);
 OriginalInstall=gBS->InstallConfigurationTable;if(SCENARIO==2){gBS->InstallConfigurationTable=Install;if(Pad2UsbTableCrc()!=EFI_SUCCESS)Finish(FALSE);}
 s=gBS->StartImage(child,NULL,NULL);
 if(SCENARIO==2){gBS->InstallConfigurationTable=OriginalInstall;if(Pad2UsbTableCrc()!=EFI_SUCCESS)Finish(FALSE);}
 if(SCENARIO==1)Finish(FALSE);
 BOOLEAN pass=VmFdt(system)==oldFdt;
 if(SCENARIO==3){pass=pass&&EFI_ERROR(s)&&!Context.ChildSeen&&HasInitrd();if(gBS->UninstallMultipleProtocolInterfaces(dummyHandle,&dpGuid,&VmInitrdPath,&VmLoadFileGuid,&Dummy,NULL)!=EFI_SUCCESS)pass=FALSE;VmUart("PAD2 UKI EXISTING INITRD REFUSED\r\n");}
 else if(SCENARIO==2||SCENARIO==4){
  pass=pass&&EFI_ERROR(s)&&!Context.FdtMatched&&(SCENARIO==2?Context.InstallFailures==1:Context.FixupCalls==1);
  pass=pass&&(FAIL_CLOSED?Context.ChildSeen==0:Context.ChildSeen==1);
  if(pass&&FAIL_CLOSED)VmUart("PAD2 UKI DTB FAILURE BLOCKED CHILD\r\n");
 }
 else pass=pass&&s==EFI_SUCCESS&&Context.ChildSeen==1&&Context.FdtMatched&&Context.CommandMatched&&Context.InitrdMatched;
 if(SCENARIO==5)pass=pass&&Context.FixupCalls==1;
 if(SCENARIO==6)pass=pass&&Context.FixupCalls==2;
 if(SCENARIO>=4){if(gBS->UninstallMultipleProtocolInterfaces(fixupHandle,&fixupGuid,&FixupProtocol,NULL)!=EFI_SUCCESS)pass=FALSE;if(pass)VmUart("PAD2 UKI FIXUP PROTOCOL PATH PASS\r\n");}
 pass=pass&&!HasInitrd()&&!Context.CleanupCount;
 if(pass)VmUart("PAD2 UKI PARENT RESTORED FDT AND INITRD PASS\r\n");Finish(pass);return EFI_SUCCESS;
}

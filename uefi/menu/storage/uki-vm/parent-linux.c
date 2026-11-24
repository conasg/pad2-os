/* VM-only real Linux UKI launcher. No Pad2 native hardware access. */
#include "Contract.h"
static EFI_BOOT_SERVICES *gBS;
static EFI_EXIT_BOOT_SERVICES CoreExit;
static UINTN CleanupCount,ActualExitCount;
static VOID Pad2Stop(CHAR16 *message,EFI_STATUS status){(VOID)message;(VOID)status;VmUart("PAD2 LINUX UKI TERMINAL FAIL\r\n");VmExit(1);}
#include "../../usb/Pad2UsbHandoff.h"
static EFI_STATUS EFIAPI Cleanup(VOID *context){
 (VOID)context;CleanupCount++;
 EFI_TPL old=gBS->RaiseTPL(TPL_NOTIFY);gBS->RestoreTPL(old);
 if(old!=TPL_APPLICATION||CleanupCount!=1)return EFI_ACCESS_DENIED;
 VOID *p=NULL;EFI_STATUS s=gBS->AllocatePool(EfiBootServicesData,4096,&p);
 if(!EFI_ERROR(s))s=gBS->FreePool(p);
 if(s==EFI_SUCCESS)VmUart("PAD2 REAL LINUX APPLICATION TPL CLEANUP PASS\r\n");
 return s;
}
static EFI_STATUS EFIAPI ObserveExit(EFI_HANDLE image,UINTN key){
 ActualExitCount++;
 if(BRIDGE&&CleanupCount!=1)Pad2Stop(L"Cleanup count",EFI_COMPROMISED_DATA);
 VmUart(BRIDGE?"PAD2 REAL LINUX REFRESHED EXIT CALL\r\n":"PAD2 REAL LINUX DIRECT EXIT CALL\r\n");
 EFI_STATUS s=CoreExit(image,key);
 if(s==EFI_SUCCESS)VmUart("PAD2 REAL LINUX CORE EXIT SUCCESS\r\n");
 else VmUart("PAD2 REAL LINUX CORE EXIT RETRY\r\n");
 return s;
}
EFI_STATUS EFIAPI EfiMain(EFI_HANDLE image,EFI_SYSTEM_TABLE *system){
 gBS=system->BootServices;
 EFI_GUID loadedGuid=EFI_LOADED_IMAGE_PROTOCOL_GUID,dpGuid=EFI_DEVICE_PATH_PROTOCOL_GUID;
 EFI_LOADED_IMAGE_PROTOCOL *loaded=NULL;EFI_DEVICE_PATH_PROTOCOL *dp=NULL;
 if(gBS->HandleProtocol(image,&loadedGuid,(VOID **)&loaded)!=EFI_SUCCESS||
    gBS->HandleProtocol(loaded->DeviceHandle,&dpGuid,(VOID **)&dp)!=EFI_SUCCESS)VmExit(1);
 UINTN n=0;UINT8 *raw=(VOID *)dp;
 for(;;){UINTN size=raw[n+2]|((UINTN)raw[n+3]<<8);if(size<4||n+size>4096)VmExit(1);if(raw[n]==0x7f&&raw[n+1]==0xff)break;n+=size;}
 CONST CHAR16 name[]=L"\\EFI\\PAD2\\LINUX.EFI";UINTN node=4+sizeof(name);UINT8 *path=NULL;
 if(gBS->AllocatePool(EfiBootServicesData,n+node+4,(VOID **)&path)!=EFI_SUCCESS)VmExit(1);
 for(UINTN i=0;i<n;i++)path[i]=raw[i];path[n]=4;path[n+1]=4;path[n+2]=(UINT8)node;path[n+3]=(UINT8)(node>>8);
 for(UINTN i=0;i<sizeof(name);i++)path[n+4+i]=((CONST UINT8 *)name)[i];path[n+node]=0x7f;path[n+node+1]=0xff;path[n+node+2]=4;path[n+node+3]=0;
 EFI_HANDLE child=NULL;EFI_STATUS s=gBS->LoadImage(FALSE,image,(VOID *)path,NULL,0,&child);gBS->FreePool(path);
 if(EFI_ERROR(s)){VmUart("PAD2 REAL LINUX UKI LOAD FAIL\r\n");VmExit(1);}
 CoreExit=gBS->ExitBootServices;gBS->ExitBootServices=ObserveExit;
 if(Pad2UsbTableCrc()!=EFI_SUCCESS)VmExit(1);
 if(BRIDGE&&Pad2UsbArmHandoff(Cleanup,NULL)!=EFI_SUCCESS)VmExit(1);
 VmUart(BRIDGE?"PAD2 REAL LINUX UKI BRIDGE ARMED\r\n":"PAD2 REAL LINUX UKI CONTROL\r\n");
 s=gBS->StartImage(child,NULL,NULL);(VOID)s;
 VmUart("PAD2 REAL LINUX UKI RETURNED FAIL\r\n");VmExit(1);return EFI_DEVICE_ERROR;
}

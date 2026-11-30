/* Explicit terminal RAM test; never dispatch this image at normal boot. */
#include "Pad2VcsRegistry.h"
#include "Pad2NativeService.h"
#include "Pad2VcsImage.h"
STATIC VOID Pad2VcsDeferred(UINT64 *Npa) {
 EFI_GUID DalGuid={0xae37b942,0x457f,0x4c91,{0xa1,0x96,0xd9,0x66,0x9f,0xd3,0x47,0xa3}};
 EFI_GUID VcsGuid={0x5b844124,0x1f5a,0x4e10,{0x99,0x92,0xda,0xf1,0x1c,0xbe,0xf3,0x86}};
 EFI_GUID RpmhGuid={0xe1d0b573,0xf29f,0x495d,{0x93,0x52,0xca,0x0d,0xd4,0x2a,0x0a,0x74}};
 EFI_GUID CmdGuid={0x1c34f691,0xd33d,0x4e14,{0xb8,0xf8,0x32,0xc6,0xc0,0x29,0xe9,0x5b}};
 VOID *Existing=NULL;
 if(gBS->LocateProtocol(&VcsGuid,NULL,&Existing)!=EFI_NOT_FOUND)Pad2Stop(L"Existing voltage driver",EFI_ACCESS_DENIED);
 UINT64 *Dal=Pad2FwRequire(&DalGuid,0x10002,1,L"DAL environment");
 UINT64 *Rpmh=Pad2FwRequire(&RpmhGuid,0x10001,6,L"RPMh interface");
 if(!Rpmh[19]||!Npa[4])Pad2Stop(L"Power resource methods",EFI_UNSUPPORTED);
 Pad2FwRequire(&CmdGuid,0,2,L"Command database");
 Pad2CheckNativeService();
 EFI_HANDLE *Handles=NULL;UINTN Count=0;UINT8 *DalBase=NULL;
 EFI_STATUS S=gBS->LocateHandleBuffer(ByProtocol,&gEfiLoadedImageProtocolGuid,NULL,&Count,&Handles);
 if(S!=EFI_SUCCESS)Pad2Stop(L"Locate native driver image",S);
 for(UINTN I=0;I<Count;++I){EFI_LOADED_IMAGE_PROTOCOL *L=NULL;
  if(gBS->HandleProtocol(Handles[I],&gEfiLoadedImageProtocolGuid,(VOID **)&L)!=EFI_SUCCESS||!L)continue;
  UINT64 B=(UINT64)(UINTN)L->ImageBase;
  if(Dal[1]==B+0x14a0 && Dal[2]==B+0x1524 && (UINT64)(UINTN)Dal==B+0x290b8 && L->ImageSize>=0x63310)DalBase=L->ImageBase;
 }
 FreePool(Handles);
 if(!DalBase)Pad2Stop(L"Unknown DAL driver layout",EFI_UNSUPPORTED);
 /* All32 slots, not just the prefix before the first empty slot. Native registry
  * pointers belong to trusted DAL firmware; malformed counts fail closed. */
 if(!Pad2VcsRegistryClear((UINT64 *)(DalBase+0x63100),(UINT64 *)(DalBase+0x63210)))
  Pad2Stop(L"Existing VCS instance or unavailable DAL registry",EFI_ACCESS_DENIED);
 CONST CHAR8 *Names[]={"/vcs/vdd_lpi_mx","/vcs/vdd_lpi_cx","/vcs/vdd_ssc_mx","/vcs/vdd_ssc_int"};
 for(UINTN I=0;I<4;++I){VOID *H=NULL;
  S=((EFI_STATUS(EFIAPI *)(CONST CHAR8 *,VOID **))(UINTN)Npa[19])(Names[I],&H);
  if(S!=EFI_SUCCESS||H)Pad2Stop(L"Existing or indeterminate rail resource",EFI_ACCESS_DENIED);
 }
 Pad2Message(L"Starting the two ADSP power resources...\r\n");
 EFI_HANDLE Image=NULL;
 S=gBS->LoadImage(FALSE,gImageHandle,NULL,(VOID *)Pad2VcsImage,sizeof(Pad2VcsImage),&Image);
 if(S!=EFI_SUCCESS)Pad2Stop(L"Load restricted power driver",S);
 S=gBS->StartImage(Image,NULL,NULL);
 if(S!=EFI_SUCCESS)Pad2Stop(L"Initialize restricted power driver; reset required",S);
 EFI_LOADED_IMAGE_PROTOCOL *Loaded=NULL;
 S=gBS->HandleProtocol(Image,&gEfiLoadedImageProtocolGuid,(VOID **)&Loaded);
 if(S!=EFI_SUCCESS||!Loaded||Loaded->ImageSize<0xb500)Pad2Stop(L"Power driver identity",EFI_COMPROMISED_DATA);
 UINT8 *B=Loaded->ImageBase;UINT64 *V=NULL;
 S=gBS->LocateProtocol(&VcsGuid,NULL,(VOID **)&V);
 if(S!=EFI_SUCCESS||(UINT8 *)V!=B+0x9130)Pad2Stop(L"Unexpected voltage instance",EFI_COMPROMISED_DATA);
 for(UINTN I=0;I<4;++I){VOID *H=NULL;
  S=((EFI_STATUS(EFIAPI *)(CONST CHAR8 *,VOID **))(UINTN)Npa[19])(Names[I],&H);
  if(S!=EFI_SUCCESS||!H)Pad2Stop(L"Power resource publication incomplete",EFI_NOT_READY);
 }
#ifdef PAD2_VCS_CONTINUE_LOAD
 Pad2Message(L"Restricted power initialization verified.\r\n");
 return;
#else
 Pad2Message(L"RESTRICTED POWER INITIALIZATION COMPLETE\r\nNo PMIC mode change or firmware start performed.\r\nPhysical reset required.\r\n");
 for(;;)CpuDeadLoop();
#endif
}

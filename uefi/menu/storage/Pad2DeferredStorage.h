/* Standard drivers are PE data, not dispatchable firmware-volume entries.
 * StartImage is allowed to auto-connect only after all physical GPTs pass.
 */
#include "Pad2StandardDrivers.h"
STATIC VOID Pad2ActivateStandardStorage(VOID) {
  CONST VOID *Images[]={Pad2DiskIoDriver,Pad2PartitionDriver,Pad2FatDriver};
  UINTN Sizes[]={sizeof(Pad2DiskIoDriver),sizeof(Pad2PartitionDriver),sizeof(Pad2FatDriver)};
  for(UINTN I=0;I<3;++I) {
    EFI_HANDLE Driver=NULL;
    EFI_STATUS Status=gBS->LoadImage(FALSE,gImageHandle,NULL,(VOID *)Images[I],Sizes[I],&Driver);
    if(EFI_ERROR(Status))Pad2Stop(L"Load deferred standard driver",Status);
    Status=gBS->StartImage(Driver,NULL,NULL);
    if(EFI_ERROR(Status))Pad2Stop(L"Start deferred standard driver",Status);
  }
}

#ifdef PAD2_SHUTDOWN_CHANNEL
#include "Pad2ShutdownChannel.h"
#endif
#ifdef PAD2_FIRMWARE_PREFLIGHT
#include "Pad2FirmwarePreflight.h"
#endif
/* Valid only with the pinned acknowledgement-checking test driver. */
STATIC VOID Pad2PrepareShutdown(VOID) {
#ifdef PAD2_FIRMWARE_PREFLIGHT
 Pad2FirmwarePreflight();
 return;
#endif
 EFI_GUID Guid={0x7429eb07,0xf2e3,0x4a6b,{0xaa,0x96,0xc9,0x09,0xcd,0x95,0x6e,0xf7}};
 UINT64 *Protocol=NULL;
 EFI_STATUS Status=gBS->LocateProtocol(&Guid,NULL,(VOID **)&Protocol);
 if(EFI_ERROR(Status) || !Protocol)Pad2Stop(L"Shutdown notification protocol",EFI_NOT_READY);
 if(Protocol[0]!=0x10009 || !Protocol[19])Pad2Stop(L"Shutdown notification ABI",EFI_UNSUPPORTED);
#ifdef PAD2_SHUTDOWN_CHANNEL
 Pad2OpenShutdownChannel(Protocol);
#endif
 Pad2Message(L"Waiting for charging firmware to acknowledge shutdown...\r\n");
 Status=((EFI_STATUS (EFIAPI *)(VOID))(UINTN)Protocol[19])();
 if(Status!=EFI_SUCCESS)Pad2Stop(L"Shutdown not acknowledged; reset required",Status);
 Pad2Message(L"Shutdown acknowledged. Powering off.\r\n");
 gBS->Stall(1000000);
}

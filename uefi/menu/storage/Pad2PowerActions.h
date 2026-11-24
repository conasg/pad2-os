/* Explicit selections only; never stored in BootOrder or used as a default.
 * The platform's PSCI ResetSystem ignores ResetData, so Fastboot does not pass a
 * reset string: it leaves ABL's "bootloader" restart reason in the PMIC first, as
 * Linux does (Pad2RebootReason.h), then makes an ordinary cold reset. */
#include "Pad2RebootReason.h"
#ifdef PAD2_SHUTDOWN_NOTIFY
#include "Pad2ShutdownNotify.h"
#endif
#if defined(PAD2_USB_FIRMWARE) && defined(PAD2_USB_PMIC_SHUTDOWN_DIAGNOSTICS_RVA) && !defined(PAD2_STOCK_UFS)
#include "Pad2UsbShutdown.h"
#endif
/* Daily menu (PAD2_STOCK_UFS): Shut down is native (allow_kpoc flag, then system-off).
 * After a USB session it takes the same full cleanup as Reboot (Pad2UsbChildReturned:
 * host quiesce, drive power off, Type-C re-detect, ADSP stop, OS mode) instead of the
 * research path that keeps ADSP running for a shutdown notification. */
#define PAD2_POWER_ACTION_COUNT 3
STATIC CONST CHAR8 *Pad2PowerLabel(UINTN Action) {
#ifdef PAD2_SHUTDOWN_STATE_AUDIT
  return Action==0?"Reboot":Action==1?"Capture shutdown state":Action==2?"Fastboot":"Invalid device action";
#else
  return Action==0?"Reboot":Action==1?"Shut down":Action==2?"Fastboot":"Invalid device action";
#endif
}
STATIC EFI_STATUS Pad2RunPowerAction(UINTN Action) {
  if(Action>=PAD2_POWER_ACTION_COUNT)return EFI_INVALID_PARAMETER;
  if(Action==2){
#if defined(PAD2_USB_FIRMWARE) && defined(PAD2_STOCK_UFS)
    Pad2UsbChildReturned(); /* USB teardown before writing the restart reason */
#endif
    EFI_STATUS R=Pad2SetRebootReasonBootloader();
    if(EFI_ERROR(R))return R; /* nothing reset; the menu says which step failed */
  }
#if defined(PAD2_USB_FIRMWARE) && defined(PAD2_USB_PMIC_SHUTDOWN_DIAGNOSTICS_RVA) && !defined(PAD2_STOCK_UFS)
  if(Action==1){
    EFI_STATUS S=Pad2UsbShutdownPrepare();
    if(S!=EFI_SUCCESS){Pad2UsbShutdownFailure(S);return S;}
#ifdef PAD2_ANDROID_ROLE_SHUTDOWN
    Pad2Message(L"Type-C dual-role request verified. Powering off.\r\n");
#else
    Pad2Message(L"Shutdown acknowledged. Powering off.\r\n");
#endif
    mPad2ShutdownCheck=L"Wait before final system-off";
    S=gBS->Stall(1000000);
    if(S!=EFI_SUCCESS){Pad2UsbShutdownFailure(S);return S;}
    mPad2ShutdownCheck=L"Final system-off returned";
    gRT->ResetSystem(EfiResetShutdown,EFI_SUCCESS,0,NULL);
    Pad2UsbShutdownFailure(EFI_DEVICE_ERROR);
    return EFI_DEVICE_ERROR;
  }
#endif
  #ifdef PAD2_SHUTDOWN_NOTIFY
  if(Action==1)Pad2PrepareShutdown();
  #endif
#ifdef PAD2_USB_FIRMWARE
  Pad2UsbChildReturned(); /* explicit end of an active USB session */
#endif
  gRT->ResetSystem(Action==1?EfiResetShutdown:EfiResetCold,EFI_SUCCESS,0,NULL);
#ifdef PAD2_SHUTDOWN_CHANNEL
  if(Action==1)Pad2Stop(L"Power-off returned; reset required",EFI_DEVICE_ERROR);
#endif
  /* A successful reset cannot return. Keep the menu usable on failure. */
  return EFI_DEVICE_ERROR;
}

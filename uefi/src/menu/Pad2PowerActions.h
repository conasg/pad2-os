/* SPDX-License-Identifier: GPL-2.0-only */
/* Explicit power actions (Reboot, Shut down, Fastboot); never stored in BootOrder.
 * Fastboot leaves ABL's "bootloader" restart reason in PMIC SDAM via raw SPMI
 * (Pad2RebootReason.h), then issues a standard PSCI cold reset. */
#ifndef PAD2_POWER_ACTIONS_H
#define PAD2_POWER_ACTIONS_H

#include "Pad2RebootReason.h"

#define PAD2_POWER_ACTION_COUNT 3

STATIC CONST CHAR8 *
Pad2PowerLabel (
  IN UINTN Action
  )
{
  return Action == 0 ? "Reboot" :
         Action == 1 ? "Shut down" :
         Action == 2 ? "Fastboot" : "Invalid device action";
}

STATIC EFI_STATUS
Pad2RunPowerAction (
  IN UINTN Action
  )
{
  if (Action >= PAD2_POWER_ACTION_COUNT) {
    return EFI_INVALID_PARAMETER;
  }
  Pad2DiagnosticScreen ();
  if (Action == 2) {
    EFI_STATUS R = Pad2SetRebootReasonBootloader ();
    if (EFI_ERROR (R)) {
      return R;
    }
  }
  Pad2UfsQuiesceHardware ();
  gRT->ResetSystem (Action == 1 ? EfiResetShutdown : EfiResetCold, EFI_SUCCESS, 0, NULL);
  if (Action == 1) {
    Pad2Stop (L"Power-off returned; reset required", EFI_DEVICE_ERROR);
  }
  return EFI_DEVICE_ERROR;
}

#endif /* PAD2_POWER_ACTIONS_H */

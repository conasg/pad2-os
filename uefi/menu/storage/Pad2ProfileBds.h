/* Boot-menu side of the timing build (patch-profile.py; --boot-profile). Included by
 * Pad2RamBoot.c. Reads the DXE dispatcher's table (profiling/Pad2ProfileDispatcher.h) and
 * the shim/SEC counters (HOB), adds the menu's own steps as records, and copies the
 * report into Linux's device tree at /chosen/caihong,uefi-profile-v1.
 *
 * Unlike the v10 timing build (profiling/Pad2ProfileMenu.h) nothing here stops the boot:
 * a missing table or a full device tree only means no report.
 */
#include "Pad2BootProfile.h"
#define PAD2_PROFILE_PHASE_STORAGE 0x50  /* platform UFS driver + ESP discovery */
#define PAD2_PROFILE_PHASE_ENTRIES 0x52  /* BOOT0/BOOT1.BIN import */
#define PAD2_PROFILE_PHASE_LINUX   0x54  /* Linux files read and hashed (after the choice) */
STATIC PAD2_BOOT_PROFILE *mPad2BootProfile;

STATIC VOID Pad2ProfileMenuEntry(VOID) {
  EFI_GUID ProfileGuid = PAD2_PROFILE_GUID, HobGuid = PAD2_PROFILE_HOB_GUID;
  PAD2_BOOT_PROFILE *P = NULL;
  VOID *Hob;
  UINT64 Early[4], Entered = Pad2ProfileCounter();
  for (UINTN I = 0; I < gST->NumberOfTableEntries; ++I)
    if (CompareGuid(&gST->ConfigurationTable[I].VendorGuid, &ProfileGuid)) {
      P = gST->ConfigurationTable[I].VendorTable;
      break;
    }
  if (P == NULL || P->Signature != PAD2_PROFILE_SIGNATURE || P->Version != 1 ||
      P->Capacity != PAD2_PROFILE_CAPACITY || P->Count > PAD2_PROFILE_CAPACITY ||
      P->Frequency != Pad2ProfileFrequency()) return;
  Hob = GetFirstGuidHob(&HobGuid);
  if (Hob == NULL || GET_GUID_HOB_DATA_SIZE(Hob) != sizeof(Early)) return;
  CopyMem(Early, GET_GUID_HOB_DATA(Hob), sizeof(Early));
  if (Early[0] != 1 || Early[1] != P->Frequency || Early[2] > Early[3] ||
      Early[3] > P->FirstDispatch || P->FirstDispatch > Entered) return;
  P->ShimEntry = Early[2];
  P->SecEntry = Early[3];
  P->MenuEntry = Entered;
  mPad2BootProfile = P;
}
STATIC VOID Pad2ProfileMenuVisible(VOID) {
  if (mPad2BootProfile != NULL && mPad2BootProfile->MenuVisible == 0)
    mPad2BootProfile->MenuVisible = Pad2ProfileCounter();
  if (mPad2BootProfile != NULL && mPad2BootProfile->MenuReady == 0)
    mPad2BootProfile->MenuReady = Pad2ProfileCounter();  /* buttons start before the first paint */
}
STATIC UINT32 Pad2ProfileStep(UINT32 Phase) {
  EFI_GUID Guid = PAD2_PROFILE_GUID;
  if (mPad2BootProfile == NULL) return PAD2_PROFILE_NONE;
  return Pad2ProfileBegin(mPad2BootProfile, Phase, &Guid, Pad2ProfileCounter(), 0);
}
STATIC VOID Pad2ProfileStepDone(UINT32 Index) {
  if (mPad2BootProfile != NULL) Pad2ProfileFinish(mPad2BootProfile, Index, Pad2ProfileCounter(), 0, 0);
}
STATIC VOID Pad2ProfileExport(VOID *Dtb) {
  INT32 Chosen;
  UINTN Bytes;
  if (mPad2BootProfile == NULL || mPad2BootProfile->MenuVisible == 0 ||
      mPad2BootProfile->Count > PAD2_PROFILE_CAPACITY || Dtb == NULL || FdtCheckHeader(Dtb) != 0) return;
  Chosen = FdtPathOffset(Dtb, "/chosen");
  if (Chosen < 0) return;
  Bytes = OFFSET_OF(PAD2_BOOT_PROFILE, Records) + mPad2BootProfile->Count * sizeof(PAD2_PROFILE_RECORD);
  FdtSetProp(Dtb, Chosen, "caihong,uefi-profile-v1", mPad2BootProfile, (UINT32)Bytes);
}

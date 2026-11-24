/* Included by Pad2RamBoot.c, after its ordinary helper definitions. */
#include "Pad2BootProfile.h"
STATIC PAD2_BOOT_PROFILE *mPad2BootProfile;

STATIC VOID Pad2ProfileMenuEntry(VOID) {
  EFI_GUID ProfileGuid = PAD2_PROFILE_GUID, HobGuid = PAD2_PROFILE_HOB_GUID;
  VOID *Hob;
  UINT64 Early[4];
  UINTN I;
  UINT64 Entered = Pad2ProfileCounter();
  for (I = 0; I < gST->NumberOfTableEntries; ++I) {
    if (CompareGuid(&gST->ConfigurationTable[I].VendorGuid, &ProfileGuid)) {
      mPad2BootProfile = gST->ConfigurationTable[I].VendorTable;
      break;
    }
  }
  if (mPad2BootProfile == NULL ||
      mPad2BootProfile->Signature != PAD2_PROFILE_SIGNATURE ||
      mPad2BootProfile->Version != 1 ||
      mPad2BootProfile->Capacity != PAD2_PROFILE_CAPACITY ||
      mPad2BootProfile->Count > PAD2_PROFILE_CAPACITY ||
      mPad2BootProfile->Frequency != Pad2ProfileFrequency())
    Pad2Stop(L"Timing table", EFI_COMPROMISED_DATA);
  Hob = GetFirstGuidHob(&HobGuid);
  if (Hob == NULL || GET_GUID_HOB_DATA_SIZE(Hob) != sizeof(Early))
    Pad2Stop(L"Timing handoff", EFI_COMPROMISED_DATA);
  CopyMem(Early, GET_GUID_HOB_DATA(Hob), sizeof(Early));
  if (Early[0] != 1 || Early[1] != mPad2BootProfile->Frequency ||
      Early[1] < 1000000 || Early[1] > 2000000000ULL ||
      Early[2] > Early[3] || Early[3] > mPad2BootProfile->FirstDispatch ||
      mPad2BootProfile->FirstDispatch > Entered)
    Pad2Stop(L"Timing counter continuity", EFI_COMPROMISED_DATA);
  mPad2BootProfile->ShimEntry = Early[2];
  mPad2BootProfile->SecEntry = Early[3];
  mPad2BootProfile->MenuEntry = Entered;
}

STATIC VOID Pad2ProfileMenuVisible(VOID) {
  if (mPad2BootProfile != NULL && mPad2BootProfile->MenuVisible == 0)
    mPad2BootProfile->MenuVisible = Pad2ProfileCounter();
}

STATIC VOID Pad2ProfileMenuReady(VOID) {
  if (mPad2BootProfile != NULL && mPad2BootProfile->MenuReady == 0)
    mPad2BootProfile->MenuReady = Pad2ProfileCounter();
}

STATIC VOID Pad2ProfileExport(VOID *Dtb) {
  INT32 Chosen;
  UINTN Bytes;
  if (mPad2BootProfile == NULL || mPad2BootProfile->MenuVisible == 0 ||
      mPad2BootProfile->Count > PAD2_PROFILE_CAPACITY || FdtCheckHeader(Dtb) != 0)
    Pad2Stop(L"Timing export", EFI_COMPROMISED_DATA);
  Chosen = FdtPathOffset(Dtb, "/chosen");
  if (Chosen < 0) Pad2Stop(L"Timing chosen node", EFI_NOT_FOUND);
  Bytes = OFFSET_OF(PAD2_BOOT_PROFILE, Records) +
          mPad2BootProfile->Count * sizeof(PAD2_PROFILE_RECORD);
  if (FdtSetProp(Dtb, Chosen, "caihong,uefi-profile-v1", mPad2BootProfile,
                 (UINT32)Bytes) != 0)
    Pad2Stop(L"Timing device-tree space", EFI_OUT_OF_RESOURCES);
}

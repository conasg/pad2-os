/* Included only in DXE Dispatcher.c, after DxeMain.h and Pad2DxeTrace.h. */
#include "Pad2BootProfile.h"
STATIC PAD2_BOOT_PROFILE mPad2Profile;
STATIC UINT32 mPad2ProfileActive = PAD2_PROFILE_NONE;
STATIC EFI_GUID mPad2ProfileGuid = PAD2_PROFILE_GUID;

STATIC EFI_STATUS Pad2ProfileInitialize(VOID) {
  EFI_STATUS Status;
  if (mPad2Profile.Signature == PAD2_PROFILE_SIGNATURE) return EFI_SUCCESS;
  ZeroMem(&mPad2Profile, sizeof(mPad2Profile));
  mPad2Profile.Signature = PAD2_PROFILE_SIGNATURE;
  mPad2Profile.Version = 1;
  mPad2Profile.Capacity = PAD2_PROFILE_CAPACITY;
  mPad2Profile.Frequency = Pad2ProfileFrequency();
  mPad2Profile.FirstDispatch = Pad2ProfileCounter();
  Status = CoreInstallConfigurationTable(&mPad2ProfileGuid, &mPad2Profile);
  if (EFI_ERROR(Status)) mPad2Profile.Signature = 0;
  return Status;
}

STATIC VOID Pad2ProfileTrace(UINTN Stage, CONST EFI_GUID *Guid, UINT64 Status) {
  UINT64 Before = Pad2ProfileCounter(), After;
  Pad2TraceDriver(Stage, Guid, Status);
  After = Pad2ProfileCounter();
  mPad2Profile.TraceTicks += After - Before;
  ++mPad2Profile.TraceCalls;
  if ((Stage & 1) == 0) {
    if (mPad2ProfileActive != PAD2_PROFILE_NONE) ++mPad2Profile.InvalidPairs;
    mPad2ProfileActive = Pad2ProfileBegin(&mPad2Profile, (UINT32)Stage, Guid,
                                        After, After - Before);
  } else {
    UINT32 Index = mPad2ProfileActive;
    if (Index != PAD2_PROFILE_NONE && Index < mPad2Profile.Count &&
        (mPad2Profile.Records[Index].Phase + 1 != Stage ||
         !CompareGuid(&mPad2Profile.Records[Index].Guid, Guid))) {
      ++mPad2Profile.InvalidPairs;
    } else {
      Pad2ProfileFinish(&mPad2Profile, Index, Before, After - Before, Status);
    }
    mPad2ProfileActive = PAD2_PROFILE_NONE;
  }
}

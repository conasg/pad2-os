/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Claim-gated protection for an independently enrolled Linux ESP. This can
 * only set block RO to 1. It never enables writes, unmounts or repairs.
 * The caller must distinguish an unchanged flag observation, protected
 * unmounted device, busy/deferred recovery, and failure. None is OS acceptance.
 */
#ifndef PAD2_LINUX_ESP_PROTECTION_H
#define PAD2_LINUX_ESP_PROTECTION_H
#include "Pad2LinuxEspContext.h"
typedef enum {
  Pad2EspProtectionFailed=0, Pad2EspProtectionAlreadyObserved=1,
  Pad2EspProtectionApplied=2, Pad2EspProtectionDeferredBusy=3
} PAD2_ESP_PROTECTION_ACTION;
typedef struct {
  PAD2_ESP_PROTECTION_ACTION Action;
  int IdentityVerified, MutationAttempted, ReadOnlyObserved;
  int ClaimHeldDuringChange;
  PAD2_LINUX_ESP_ERROR Error;
} PAD2_ESP_PROTECTION_RESULT;

/* Caller retains the claimed context, including on error, for reporting and
 * cleanup. The ioctl is armed as possibly effective before entering kernel. */
static int Pad2LinuxEspProtectClaimed(PAD2_LINUX_ESP_CONTEXT *c,
                                     PAD2_ESP_PROTECTION_RESULT *result) {
  memset(result,0,sizeof(*result));result->ReadOnlyObserved=-1;
  if(c->Failed) { result->Error=c->Error;return 0; }
  if(!c->Ready || !c->PartitionClaim || c->ExpectedReadOnly!=0) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"protection requires a verified unprotected exclusive partition claim",0);
    result->Error=c->Error;return 0;
  }
  if(!Pad2LinuxEspRevalidate(c)) { result->Error=c->Error;return 0; }
  result->IdentityVerified=1;result->ClaimHeldDuringChange=1;result->MutationAttempted=1;
  int one=1;
  if(ioctl(c->PartitionFd,BLKROSET,&one)) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspProtectionError,"set ESP read-only failed; action may have taken effect",errno);
    int actual=-1;if(ioctl(c->PartitionFd,BLKROGET,&actual)==0 && (actual==0||actual==1))result->ReadOnlyObserved=actual;
    result->Error=c->Error;return 0;
  }
  int actual=-1;
  if(ioctl(c->PartitionFd,BLKROGET,&actual)) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspProtectionError,"ESP read-only readback failed",errno);
    result->Error=c->Error;return 0;
  }
  result->ReadOnlyObserved=actual;
  if(actual!=1) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspProtectionError,"ESP read-only readback mismatch",0);
    result->Error=c->Error;return 0;
  }
  c->ExpectedReadOnly=1; /* Only this confirmed, claimed tightening changes policy. */
  if(!Pad2LinuxEspRevalidate(c)) { result->Error=c->Error;return 0; }
  result->Action=Pad2EspProtectionApplied;return 1;
}

/* A short standalone guard suitable for later enrolled service integration.
 * BSD shared parent locks cooperate with udev's existing worker lock. Every
 * fresh probe rebinds/revalidates; no failed/stale observation authorizes ioctl.
 * Busy is returned only after separate full identity verification at RO0.
 */
static PAD2_ESP_PROTECTION_ACTION Pad2LinuxEspProtectionGuard(
    const char *partition,const char *parent,const PAD2_ESP_IDENTITY *expected,
    PAD2_ESP_PROTECTION_RESULT *result) {
  memset(result,0,sizeof(*result));result->ReadOnlyObserved=-1;
  PAD2_LINUX_ESP_CONTEXT context;Pad2LinuxEspInit(&context);
  if(Pad2LinuxEspOpen(&context,partition,parent,expected,Pad2LinuxEspSharedObserver,0)) {
    result->IdentityVerified=1;result->ReadOnlyObserved=1;
    result->Action=Pad2EspProtectionAlreadyObserved;
    Pad2LinuxEspClose(&context);return result->Action;
  }
  PAD2_LINUX_ESP_ERROR first=context.Error;Pad2LinuxEspClose(&context);
  if(first.Code!=Pad2LinuxEspProtectionError) { result->Error=first;return Pad2EspProtectionFailed; }
  Pad2LinuxEspInit(&context);
  if(Pad2LinuxEspOpenExpectedProtection(&context,partition,parent,expected,Pad2LinuxEspSharedObserver,1,0)) {
    int ok=Pad2LinuxEspProtectClaimed(&context,result);
    Pad2LinuxEspClose(&context);return ok?result->Action:Pad2EspProtectionFailed;
  }
  PAD2_LINUX_ESP_ERROR claim_error=context.Error;Pad2LinuxEspClose(&context);
  if(claim_error.SystemError!=EBUSY) { result->Error=claim_error;return Pad2EspProtectionFailed; }
  /* No change is allowed on busy media. Prove which enrolled device was busy,
   * rather than treating a path or EBUSY alone as identity. */
  Pad2LinuxEspInit(&context);
  if(!Pad2LinuxEspOpenExpectedProtection(&context,partition,parent,expected,Pad2LinuxEspSharedObserver,0,0)) {
    result->Error=context.Error;Pad2LinuxEspClose(&context);return Pad2EspProtectionFailed;
  }
  result->IdentityVerified=1;result->ReadOnlyObserved=0;
  result->Error=claim_error;
  result->Action=Pad2EspProtectionDeferredBusy;
  Pad2LinuxEspClose(&context);return result->Action;
}
#endif

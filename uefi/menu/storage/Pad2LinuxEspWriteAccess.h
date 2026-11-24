/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * One claimed, health-gated RO1 -> RO0 transition under the original owner.
 * No path reopening, mount, claim release, publication or automatic retry.
 * The trusted callback must bind the live index/journal and durably record
 * access_enable_intent. This primitive cannot establish that from a bool.
 */
#ifndef PAD2_LINUX_ESP_WRITE_ACCESS_H
#define PAD2_LINUX_ESP_WRITE_ACCESS_H
#include "Pad2LinuxEspHealth.h"

typedef int (*PAD2_LINUX_ESP_ARM_WRITE)(const PAD2_LINUX_ESP_CONTEXT *,void *);
typedef struct {
  PAD2_LINUX_ESP_HEALTH_RESULT Health;
  int IntentCallbackReturned, IntentAcknowledged;
  int MutationAttempted, ReadOnlyObserved, Enabled;
  PAD2_LINUX_ESP_ERROR Error;
} PAD2_LINUX_ESP_WRITE_RESULT;

/* Return exactly 1 from arm only after the durable, bound intent succeeds.
 * A callback is trusted coordinator code, never worker input or an old report.
 * It must not mutate/close/rebind the context or release any retained resource.
 * A non-successful ioctl can still have taken effect; preserve the context and
 * the original error for explicit cleanup using the observed protection state.
 */
static int Pad2LinuxEspEnableWriteAccess(PAD2_LINUX_ESP_CONTEXT *c,
    const PAD2_LINUX_ESP_HEALTH_CONFIG *config, PAD2_LINUX_ESP_ARM_WRITE arm,
    void *opaque, PAD2_LINUX_ESP_WRITE_RESULT *result) {
  if(!result) {
    if(c)Pad2LinuxEspSetError(c,Pad2LinuxEspInputError,"write-access result required",0);
    return 0;
  }
  memset(result,0,sizeof(*result));result->ReadOnlyObserved=-1;
  if(!c)return 0;
  if(c->Failed){result->Error=c->Error;return 0;}
  if(!c->Ready || !c->OwnsResources || c->Lock!=Pad2LinuxEspExclusiveOwner ||
     !c->PartitionClaim || c->ExpectedReadOnly!=1 || c->RecoveryOnly ||
     c->CleanupSource || !arm) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"write access requires original protected exclusive claimed owner and durable-intent callback",0);
    result->Error=c->Error;return 0;
  }
  if(!Pad2LinuxEspHealth(c,config,&result->Health)) {
    result->Error=c->Error;return 0;
  }
  PAD2_LINUX_ESP_CONTEXT before=*c;
  int acknowledged=arm(c,opaque);
  result->IntentCallbackReturned=1;
  if(memcmp(&before,c,sizeof(before)) || acknowledged!=1) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"durable write intent refused or changed retained native owner",0);
    result->Error=c->Error;return 0;
  }
  result->IntentAcknowledged=1;
  if(!Pad2LinuxEspRevalidate(c)){result->Error=c->Error;return 0;}
  int zero=0;result->MutationAttempted=1;
  if(ioctl(c->PartitionFd,BLKROSET,&zero)) {
    int saved=errno,actual=-1;
    if(!ioctl(c->PartitionFd,BLKROGET,&actual) && (actual==0||actual==1))result->ReadOnlyObserved=actual;
    Pad2LinuxEspSetError(c,Pad2LinuxEspProtectionError,"enable ESP writes failed; action may have taken effect",saved);
    result->Error=c->Error;return 0;
  }
  int actual=-1;
  if(ioctl(c->PartitionFd,BLKROGET,&actual)) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspProtectionError,"write-access readback failed; action may have taken effect",errno);
    result->Error=c->Error;return 0;
  }
  result->ReadOnlyObserved=actual;
  if(actual!=0) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspProtectionError,"write-access readback mismatch",0);
    result->Error=c->Error;return 0;
  }
  c->ExpectedReadOnly=0; /* Confirmed transition only, never a general setter. */
  if(!Pad2LinuxEspRevalidate(c)){result->Error=c->Error;return 0;}
  result->Enabled=1;return 1;
}
#endif

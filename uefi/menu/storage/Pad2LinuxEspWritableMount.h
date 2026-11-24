/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Release only the original enabled owner's partition claim for its supervised
 * writable mount. The parent BSD lock and binding remain held. No mount,
 * write-enable, path adoption or retry; ambiguity retires ordinary permission.
 */
#ifndef PAD2_LINUX_ESP_WRITABLE_MOUNT_H
#define PAD2_LINUX_ESP_WRITABLE_MOUNT_H
#include "Pad2LinuxEspWriteAccess.h"
typedef struct {
  int IntentAcknowledged, CloseAttempted, OwnClaimReleased, Verified;
  PAD2_LINUX_ESP_ERROR Error;
} PAD2_LINUX_ESP_MOUNT_RELEASE_RESULT;

/* access must be the retained result from this owner's actual enable action;
 * the native coordinator owns it, never decodes it from a worker message.
 * arm records the exact owned namespace/target intent before claim release.
 */
static int Pad2LinuxEspReleaseForWritableMount(PAD2_LINUX_ESP_CONTEXT *c,
    const PAD2_LINUX_ESP_WRITE_RESULT *access,PAD2_LINUX_ESP_ARM_WRITE arm,
    void *opaque,PAD2_LINUX_ESP_MOUNT_RELEASE_RESULT *result){
  if(!result){if(c)Pad2LinuxEspSetError(c,Pad2LinuxEspInputError,"mount-release result required",0);return 0;}
  memset(result,0,sizeof(*result));
  if(!c)return 0;if(c->Failed){result->Error=c->Error;return 0;}
  if(!c->Ready||!c->OwnsResources||c->Lock!=Pad2LinuxEspExclusiveOwner||
     !c->PartitionClaim||c->ExpectedReadOnly!=0||c->RecoveryOnly||c->CleanupSource||
     !access||access->Enabled!=1||access->ReadOnlyObserved!=0||
     access->IntentAcknowledged!=1||access->Health.Completed!=1||!arm){
    Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"writable mount requires the original enabled claimed owner",0);goto failed;
  }
  if(!Pad2LinuxEspRevalidate(c))goto failed;
  PAD2_LINUX_ESP_CONTEXT before=*c;
  if(arm(c,opaque)!=1||memcmp(&before,c,sizeof(before))){
    Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"mount intent refused or changed native owner",0);goto failed;
  }
  result->IntentAcknowledged=1;if(!Pad2LinuxEspRevalidate(c))goto failed;
  int fresh=open(c->PartitionNode,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
  if(fresh<0){Pad2LinuxEspSetError(c,Pad2LinuxEspIoError,"unclaimed partition reference unavailable",errno);goto failed;}
  if(!Pad2LinuxEspNodeSame(c,c->PartitionNode,fresh,&c->PartitionStat)){close(fresh);goto failed;}
  if(flock(fresh,LOCK_SH|LOCK_NB)){
    int saved=errno;close(fresh);Pad2LinuxEspSetError(c,Pad2LinuxEspLockError,"unclaimed partition reference lock failed",saved);goto failed;
  }
  if(!Pad2LinuxEspRevalidate(c)){close(fresh);goto failed;}
  int old=c->PartitionFd;c->PartitionFd=fresh;c->PartitionClaim=0;result->CloseAttempted=1;
  if(close(old)){Pad2LinuxEspSetError(c,Pad2LinuxEspIoError,"old claim reference close failed; release may have taken effect",errno);goto failed;}
  result->OwnClaimReleased=1;if(!Pad2LinuxEspRevalidate(c))goto failed;
  result->Verified=1;return 1;
failed:result->Error=c->Error;return 0;
}
#endif

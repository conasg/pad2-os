/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Cleanup binding from a failed owner or explicit normal end of publication.
 * Never resets an error or reopens/replaces the retained parent lock.
 * Owns descriptor references and work buffers; Close cannot close originals.
 * Read-only descriptors only. Does not enable writes, mount, repair, publish
 * or certify restoration. Serialize callers; only explicit normal completion
 * retires the original role. Keep its other fields stable during binding.
 */
#ifndef PAD2_LINUX_ESP_RECOVERY_H
#define PAD2_LINUX_ESP_RECOVERY_H
#include "Pad2LinuxEspProtection.h"
typedef enum { Pad2CleanupNoOrigin, Pad2CleanupFailedOwner, Pad2CleanupNormalEnd } PAD2_LINUX_ESP_CLEANUP_ORIGIN;
typedef struct {
  PAD2_LINUX_ESP_CONTEXT Context;
  PAD2_LINUX_ESP_ERROR OriginalError;
  PAD2_LINUX_ESP_CLEANUP_ORIGIN Origin;
} PAD2_LINUX_ESP_RECOVERY;

static void Pad2LinuxEspRecoveryInit(PAD2_LINUX_ESP_RECOVERY *r) {
  memset(r,0,sizeof(*r));Pad2LinuxEspInit(&r->Context);
  r->Context.RecoveryOnly=1;
}
static void Pad2LinuxEspRecoveryClose(PAD2_LINUX_ESP_RECOVERY *r) {
  Pad2LinuxEspClose(&r->Context);
}
static int Pad2LinuxEspCleanupBindingOpen(const PAD2_LINUX_ESP_CONTEXT *owner,
    int expected_readonly,PAD2_LINUX_ESP_RECOVERY *r,PAD2_LINUX_ESP_CLEANUP_ORIGIN origin) {
  PAD2_LINUX_ESP_CONTEXT *c=&r->Context;
  if(c->OwnsResources||c->Ready||c->Failed||!c->RecoveryOnly||c->CleanupSource) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"recovery binding must be initialized and unused",0);return 0;
  }
  if(!owner||!Pad2LinuxEspOwnerMatches(owner)||!owner->OwnsResources||!owner->Ready||
     (owner->RecoveryOnly&&!owner->CleanupSource)||
     (owner->CleanupSource&&!owner->RecoveryOnly)||
     (origin!=Pad2CleanupFailedOwner&&origin!=Pad2CleanupNormalEnd)||
     (origin==Pad2CleanupFailedOwner&&(!owner->Failed||owner->Error.Code==Pad2LinuxEspNoError))||
     (origin==Pad2CleanupNormalEnd&&(owner->Failed||owner->Error.Code!=Pad2LinuxEspNoError||!owner->CleanupSource))||
     owner->Lock!=Pad2LinuxEspExclusiveOwner||owner->ParentFd<0||owner->PartitionFd<0||
     !owner->Before||!owner->After||(owner->PartitionClaim!=0&&owner->PartitionClaim!=1)||
     (expected_readonly!=0&&expected_readonly!=1)) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"cleanup requires a retained original owner with matching outcome",0);return 0;
  }
  r->OriginalError=owner->Error;r->Origin=origin;
  c->Expected=owner->Expected;c->Lock=Pad2LinuxEspExclusiveOwner;
  c->OwnerPid=owner->OwnerPid;c->OwnerPidNamespace=owner->OwnerPidNamespace;
  c->OwnerMountNamespace=owner->OwnerMountNamespace;
  c->ExpectedReadOnly=expected_readonly;c->PartitionClaim=1;
  c->ParentStat=owner->ParentStat;c->PartitionStat=owner->PartitionStat;
  c->DiskSequence=owner->DiskSequence;
  memcpy(c->ParentPath,owner->ParentPath,sizeof(c->ParentPath));
  memcpy(c->PartitionPath,owner->PartitionPath,sizeof(c->PartitionPath));
  memcpy(c->ParentNode,owner->ParentNode,sizeof(c->ParentNode));
  memcpy(c->PartitionNode,owner->PartitionNode,sizeof(c->PartitionNode));
  c->OwnsResources=1;
  /* F_DUPFD_CLOEXEC preserves the existing EX lock's open file description.
   * Opening the parent anew would either conflict or require dropping it. */
  c->ParentFd=fcntl(owner->ParentFd,F_DUPFD_CLOEXEC,3);
  if(c->ParentFd<0){Pad2LinuxEspSetError(c,Pad2LinuxEspIoError,"duplicate retained parent owner failed",errno);goto failed;}
  if(owner->PartitionClaim) {
    /* A second O_EXCL open would conflict with our own original claim. */
    c->PartitionFd=fcntl(owner->PartitionFd,F_DUPFD_CLOEXEC,3);
  } else {
    c->PartitionFd=open(c->PartitionNode,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_EXCL);
  }
  if(c->PartitionFd<0){Pad2LinuxEspSetError(c,Pad2LinuxEspLockError,"recovery partition claim unavailable",errno);goto failed;}
  int parent_flags=fcntl(c->ParentFd,F_GETFL),part_flags=fcntl(c->PartitionFd,F_GETFL);
  if(parent_flags<0||part_flags<0||(parent_flags&O_ACCMODE)!=O_RDONLY||(part_flags&O_ACCMODE)!=O_RDONLY) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspBindingError,"recovery descriptors must remain read-only",0);goto failed;
  }
  if(!Pad2LinuxEspNodeSame(c,c->PartitionNode,c->PartitionFd,&c->PartitionStat)||
     !Pad2LinuxEspNodeSame(c,c->ParentNode,c->ParentFd,&c->ParentStat))goto failed;
  if(!owner->PartitionClaim&&flock(c->PartitionFd,LOCK_SH|LOCK_NB)) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspLockError,"recovery partition descriptor lock unavailable",errno);goto failed;
  }
  c->Before=calloc(1,sizeof(*c->Before));c->After=calloc(1,sizeof(*c->After));
  if(!c->Before||!c->After){Pad2LinuxEspSetError(c,Pad2LinuxEspIoError,"recovery GPT work allocation failed",ENOMEM);goto failed;}
  /* Preserve the original successful binding baseline. Fresh internally valid
   * GPT metadata must not silently replace a changed enrolled snapshot. */
  memcpy(c->Before,owner->Before,sizeof(*c->Before));c->Ready=1;
  if(!Pad2LinuxEspRevalidate(c))goto failed;
  return 1;
failed:
  Pad2LinuxEspRecoveryClose(r);return 0;
}
static int Pad2LinuxEspRecoveryOpen(const PAD2_LINUX_ESP_CONTEXT *owner,
    int expected_readonly,PAD2_LINUX_ESP_RECOVERY *r) {
  return Pad2LinuxEspCleanupBindingOpen(owner,expected_readonly,r,Pad2CleanupFailedOwner);
}
/* Retire further publication before binding/claim/allocation can fail. A fresh
 * cleanup attempt can use this retired original owner again, never a derived
 * binding. If original revalidation discovers a real failure, use the failed
 * recovery entry point without clearing it. This is NOT proof of publication
 * commitment: the coordinator must inspect/record that outcome independently.
 */
static int Pad2LinuxEspEndPublication(PAD2_LINUX_ESP_CONTEXT *owner,
    PAD2_LINUX_ESP_RECOVERY *r) {
  PAD2_LINUX_ESP_CONTEXT *c=&r->Context;
  if(c->OwnsResources||c->Ready||c->Failed||!c->RecoveryOnly||c->CleanupSource) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"cleanup binding must be initialized and unused",0);return 0;
  }
  if(!owner||!Pad2LinuxEspOwnerMatches(owner)||!owner->OwnsResources||!owner->Ready||owner->Lock!=Pad2LinuxEspExclusiveOwner||
     owner->ParentFd<0||owner->PartitionFd<0||!owner->Before||!owner->After||
     (owner->RecoveryOnly&&!owner->CleanupSource)||(owner->CleanupSource&&!owner->RecoveryOnly)) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"normal completion requires a retained original exclusive owner",0);return 0;
  }
  if(owner->Failed) {
    r->OriginalError=owner->Error;c->Error=owner->Error;c->Failed=1;return 0;
  }
  int retired=owner->CleanupSource;
  owner->RecoveryOnly=1;owner->CleanupSource=1;
  if(!retired&&!Pad2LinuxEspRevalidate(owner)) {
    r->OriginalError=owner->Error;c->Error=owner->Error;c->Failed=1;return 0;
  }
  return Pad2LinuxEspCleanupBindingOpen(owner,owner->ExpectedReadOnly,r,Pad2CleanupNormalEnd);
}
/* Cleanup can legitimately have tightened RO0 to RO1 since retirement. Bind
 * the explicitly expected current state without rewriting the original
 * operation's observation/error. All fresh identity/GPT/claim checks remain.
 */
static int Pad2LinuxEspContinueNormalCleanup(const PAD2_LINUX_ESP_CONTEXT *owner,
    int expected_readonly,PAD2_LINUX_ESP_RECOVERY *r) {
  PAD2_LINUX_ESP_CONTEXT *c=&r->Context;
  if(c->OwnsResources||c->Ready||c->Failed||!c->RecoveryOnly||c->CleanupSource) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"cleanup binding must be initialized and unused",0);return 0;
  }
  if(owner&&owner->Failed) {
    r->OriginalError=owner->Error;c->Error=owner->Error;c->Failed=1;return 0;
  }
  return Pad2LinuxEspCleanupBindingOpen(owner,expected_readonly,r,Pad2CleanupNormalEnd);
}
#endif

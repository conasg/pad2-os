/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Cleanup-only protected-health -> claim release -> normal read-only mount.
 * No write enablement, repairs, payload writes, force unmount or publication.
 * Caller retires all other raw claim references, owns mount policy/namespace,
 * serializes calls and keeps the recovery object alive. Trusted root caller.
 * A mount error can have taken effect: inspect Attempted separately from
 * CallSucceeded and Verified; no automatic unmount on uncertain identity.
 */
#ifndef PAD2_LINUX_ESP_RESTORE_H
#define PAD2_LINUX_ESP_RESTORE_H
#include "Pad2LinuxEspRecovery.h"
#include "Pad2LinuxEspHealth.h"
#include <sys/mount.h>
#include <sys/statvfs.h>
typedef struct {
  PAD2_LINUX_ESP_HEALTH_RESULT Health;
  int OwnClaimReferenceReleased, MountAttempted, MountCallSucceeded, Verified;
  PAD2_LINUX_ESP_ERROR Error;
} PAD2_LINUX_ESP_RESTORE_RESULT;
static int Pad2RestoreError(PAD2_LINUX_ESP_RESTORE_RESULT *r,
    PAD2_LINUX_ESP_ERROR_CODE code,const char *message,int error) {
  r->Error.Code=code;r->Error.Message=message;r->Error.SystemError=error;return 0;
}
/* Reacquisition alone is read-only cleanup, not a health certificate. A busy
 * or changed binding remains a sticky context error; never force a claim. */
static int Pad2LinuxEspRecoveryReclaim(PAD2_LINUX_ESP_RECOVERY *r) {
  return Pad2LinuxEspChangePartitionClaim(&r->Context,1,1);
}
static int Pad2RestoreNormalMountAudit(PAD2_LINUX_ESP_CONTEXT *c,int guard,
    const char *target,PAD2_LINUX_ESP_HEALTH_RESULT *health) {
  char file[64],device[64];snprintf(file,sizeof(file),"/proc/self/fd/%d",guard);
  snprintf(device,sizeof(device),"%u:%u",major(c->PartitionStat.st_rdev),minor(c->PartitionStat.st_rdev));
  char *const args[]={"/usr/bin/python3","-I",file,"--device-number",device,"--target",(char*)target,"--phase","normal",NULL};
  int exitcode=0;if(!Pad2HealthChild(c,-1,args,guard,health,&exitcode))return 0;
  if(exitcode){Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"normal read-only mount verification refused",0);return 0;}
  return 1;
}
static int Pad2LinuxEspRecoveryRestoreMount(PAD2_LINUX_ESP_RECOVERY *recovery,
    const PAD2_LINUX_ESP_HEALTH_CONFIG *config,PAD2_LINUX_ESP_RESTORE_RESULT *result) {
  if(!result)return 0;
  memset(result,0,sizeof(*result));
  if(!recovery)return Pad2RestoreError(result,Pad2LinuxEspInputError,"cleanup binding required",0);
  PAD2_LINUX_ESP_CONTEXT *c=&recovery->Context;
  if(c->Failed){result->Error=c->Error;return 0;}
  if(!c->Ready||!c->OwnsResources||!c->RecoveryOnly||!c->PartitionClaim||
     c->ExpectedReadOnly!=1||c->Lock!=Pad2LinuxEspExclusiveOwner||!config||!config->MountTarget)
    return Pad2RestoreError(result,Pad2LinuxEspStateError,"restore requires a protected claimed cleanup binding",0);
  const char *target=config->MountTarget;char canonical[PATH_MAX];
  if(!realpath(target,canonical)||strcmp(target,canonical)||!strcmp(target,"/"))
    return Pad2RestoreError(result,Pad2LinuxEspInputError,"restore mount target must be canonical and dedicated",0);
  int targetfd=open(target,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC),guard=-1,mountedfd=-1,ok=0;
  struct stat before,current;
  if(targetfd<0)return Pad2RestoreError(result,Pad2LinuxEspIoError,"restore target unavailable",errno);
  if(fstat(targetfd,&before)||before.st_uid!=0||(before.st_mode&0022)) {
    Pad2RestoreError(result,Pad2LinuxEspInputError,"restore target must be a trusted root-owned directory",0);goto done;
  }
  if(!Pad2LinuxEspHealth(c,config,&result->Health)){result->Error=c->Error;goto done;}
  if(!Pad2HealthPin(c,config->Guard,config->GuardSha256,0,&guard)){result->Error=c->Error;goto done;}
  if(!Pad2LinuxEspChangePartitionClaim(c,0,2)){result->Error=c->Error;goto done;}
  result->OwnClaimReferenceReleased=1;
  /* Detect another original/duplicated claim or mount still alive. Never
   * interpret closing just our own claim reference as global quiescence. */
  int claim=open(c->PartitionNode,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_EXCL);
  if(claim<0){Pad2RestoreError(result,Pad2LinuxEspLockError,"another partition claim or mount remains",errno);goto done;}
  int same=Pad2LinuxEspNodeSame(c,c->PartitionNode,claim,&c->PartitionStat);
  int closed=close(claim),saved=errno;
  if(!same){result->Error=c->Error;goto done;}
  if(closed){Pad2RestoreError(result,Pad2LinuxEspIoError,"temporary cleanup claim close failed",saved);goto done;}
  if(!Pad2LinuxEspRevalidate(c)){result->Error=c->Error;goto done;}
  if(lstat(target,&current)||!S_ISDIR(current.st_mode)||current.st_dev!=before.st_dev||current.st_ino!=before.st_ino) {
    Pad2RestoreError(result,Pad2LinuxEspBindingError,"restore target directory changed",0);goto done;
  }
  char source[64],destination[64];snprintf(source,sizeof(source),"/proc/self/fd/%d",c->PartitionFd);
  snprintf(destination,sizeof(destination),"/proc/self/fd/%d",targetfd);
  result->MountAttempted=1;
  if(mount(source,destination,"vfat",MS_RDONLY|MS_NOSUID|MS_NODEV|MS_NOEXEC,NULL)) {
    Pad2RestoreError(result,Pad2LinuxEspIoError,"read-only mount failed; may have taken effect",errno);goto done;
  }
  result->MountCallSucceeded=1;
  if(!Pad2RestoreNormalMountAudit(c,guard,target,&result->Health)){result->Error=c->Error;goto done;}
  mountedfd=open(target,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
  struct statvfs flags;unsigned long required=ST_RDONLY|ST_NOSUID|ST_NODEV|ST_NOEXEC;
  if(mountedfd<0||fstat(mountedfd,&current)||current.st_dev!=c->PartitionStat.st_rdev||
     fstatvfs(mountedfd,&flags)||(flags.f_flag&required)!=required) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspBindingError,"restored mount device or policy flags differ",0);
    result->Error=c->Error;goto done;
  }
  if(!Pad2LinuxEspRevalidate(c)){result->Error=c->Error;goto done;}
  result->Verified=1;ok=1;
done:
  if(mountedfd>=0)close(mountedfd);if(guard>=0)close(guard);close(targetfd);return ok;
}
#endif

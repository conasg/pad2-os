/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Retained Linux ESP owner and supervised mount actions. No CLI or metadata
 * authorization: the indexed coordinator supplies bound durable callbacks.
 * All contexts, grants and process handles remain in this creating process.
 */
#define _GNU_SOURCE
#include "Pad2LinuxEspWritableMount.h"
#include "Pad2LinuxEspRestore.h"
#include "Pad2LinuxNamespaceSupervisor.h"

typedef int (*PAD2_UPDATE_ARM)(void *);
typedef struct {PAD2_UPDATE_ARM Call;void *Opaque;} UPDATE_CALLBACK;
typedef struct {
  PAD2_LINUX_ESP_CONTEXT Original;
  PAD2_LINUX_ESP_RECOVERY Cleanup;
  PAD2_LINUX_ESP_HEALTH_CONFIG Config;
  PAD2_LINUX_ESP_WRITE_RESULT Access;
  PAD2_LINUX_ESP_MOUNT_RELEASE_RESULT Release;
  PAD2_LINUX_ESP_RESTORE_RESULT Restored;
  PAD2_SUPERVISOR_PROFILE Profile;
  SUPERVISOR *Supervisor;
  int Role,Prepared,Retired,Reaped,MountCreated,Closed;
  char Target[512],Guard[PATH_MAX],GuardSha[65],Checker[PATH_MAX],CheckerSha[65];
  PAD2_LINUX_ESP_ERROR LastError;
} UPDATE;
uint32_t Pad2UpdateAbi(void){return 1;}

/* Independent post-owner-death guard. No inherited update handle, PID, mount,
 * journal completion or write-enable capability. Deferred/busy is not success. */
int Pad2UpdateEmergencyProtect(const char*partition,const char*parent,uint32_t block,uint64_t last,
    uint32_t number,uint64_t first,uint64_t count,const uint8_t*disk_guid,const uint8_t*part_guid,int*out){
  if(!partition||!parent||!disk_guid||!part_guid||!out||geteuid()!=0||getegid()!=0)return 0;
  PAD2_ESP_IDENTITY expected={.BlockBytes=block,.DiskLastBlock=last,.PartitionNumber=number,.FirstBlock=first,.BlockCount=count};
  memcpy(expected.DiskGuid,disk_guid,16);memcpy(expected.PartitionGuid,part_guid,16);
  PAD2_ESP_PROTECTION_RESULT result;int action=Pad2LinuxEspProtectionGuard(partition,parent,&expected,&result);
  int values[7]={action,result.IdentityVerified,result.MutationAttempted,result.ReadOnlyObserved,result.ClaimHeldDuringChange,(int)result.Error.Code,result.Error.SystemError};
  memcpy(out,values,sizeof(values));return 1;
}

static int update_arm(const PAD2_LINUX_ESP_CONTEXT *c,void *opaque){
  UPDATE_CALLBACK*cb=opaque;return Pad2LinuxEspOwnerMatches(c)&&cb&&cb->Call?cb->Call(cb->Opaque):0;
}
static int update_owner(UPDATE*u){return u&&!u->Closed&&Pad2LinuxEspOwnerMatches(u->Role==2||u->Role==3?&u->Cleanup.Context:&u->Original);}
static int update_error(UPDATE*u,PAD2_LINUX_ESP_CONTEXT*c,const char*message,int error){
  Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,message,error);u->LastError=c->Error;return 0;
}
static int update_copy(char*out,size_t capacity,const char*in){if(!in||strlen(in)>=capacity)return 0;strcpy(out,in);return 1;}

void *Pad2UpdateOpen(const char *partition,const char *parent,uint32_t block,uint64_t last,
    uint32_t number,uint64_t first,uint64_t count,const uint8_t*disk_guid,const uint8_t*part_guid,
    const char *target,const char *guard,const char *guard_sha,const char *checker,const char *checker_sha,
    const char *interpreter,const char *interpreter_sha,const char *worker,const char *worker_sha,const char *library){
  if(!disk_guid||!part_guid||geteuid()!=0||getegid()!=0)return NULL;
  UPDATE*u=calloc(1,sizeof(*u));if(!u)return NULL;
  Pad2LinuxEspInit(&u->Original);Pad2LinuxEspRecoveryInit(&u->Cleanup);u->Profile.Interpreter=u->Profile.Script=-1;u->Role=1;u->Reaped=1; /* No child exists yet. */
  if(!update_copy(u->Target,sizeof(u->Target),target)||!update_copy(u->Guard,sizeof(u->Guard),guard)||
     !update_copy(u->GuardSha,sizeof(u->GuardSha),guard_sha)||!update_copy(u->Checker,sizeof(u->Checker),checker)||
     !update_copy(u->CheckerSha,sizeof(u->CheckerSha),checker_sha)||!update_copy(u->Profile.Library,sizeof(u->Profile.Library),library))goto failed;
  char canonical[PATH_MAX];struct stat st;
  if(!realpath(target,canonical)||strcmp(target,canonical)||!strcmp(target,"/")||
     lstat(target,&st)||!S_ISDIR(st.st_mode)||st.st_uid!=0||(st.st_mode&0022))goto failed;
  PAD2_ESP_IDENTITY expected={.BlockBytes=block,.DiskLastBlock=last,.PartitionNumber=number,.FirstBlock=first,.BlockCount=count};
  memcpy(expected.DiskGuid,disk_guid,16);memcpy(expected.PartitionGuid,part_guid,16);
  if(!Pad2LinuxEspOpen(&u->Original,partition,parent,&expected,Pad2LinuxEspExclusiveOwner,0))goto failed;
  u->Config=(PAD2_LINUX_ESP_HEALTH_CONFIG){u->Guard,u->GuardSha,u->Checker,u->CheckerSha,u->Target};
  if(!Pad2HealthPin(&u->Original,interpreter,interpreter_sha,1,&u->Profile.Interpreter)||
     !Pad2HealthPin(&u->Original,worker,worker_sha,0,&u->Profile.Script))goto failed;
  return u;
failed:
  if(u->Profile.Interpreter>=0)close(u->Profile.Interpreter);if(u->Profile.Script>=0)close(u->Profile.Script);
  Pad2LinuxEspClose(&u->Original);Pad2LinuxEspRecoveryClose(&u->Cleanup);free(u);return NULL;
}

/* Existing normal RO mount must be verified before any strict unmount. A
 * failed call is not assumed to have had no effect. No lazy/forced unmount. */
int Pad2UpdatePrepare(void *opaque){
  UPDATE*u=opaque;if(!update_owner(u)||u->Role!=1||u->Prepared||u->Retired)return 0;
  PAD2_LINUX_ESP_CONTEXT*c=&u->Original;int guard=-1;PAD2_LINUX_ESP_HEALTH_RESULT observed={0};
  if(!Pad2LinuxEspRevalidate(c)||!Pad2HealthPin(c,u->Guard,u->GuardSha,0,&guard)){u->LastError=c->Error;return 0;}
  int audited=Pad2RestoreNormalMountAudit(c,guard,u->Target,&observed);close(guard);
  if(!audited){u->LastError=c->Error;return 0;}
  if(umount(u->Target))return update_error(u,c,"owned read-only unmount failed; may have taken effect",errno);
  if(!Pad2LinuxEspSetPartitionClaim(c,1)){u->LastError=c->Error;return 0;}
  u->Prepared=1;return 1;
}
int Pad2UpdateEnable(void *opaque,PAD2_UPDATE_ARM callback,void *argument){
  UPDATE*u=opaque;if(!update_owner(u)||u->Role!=1||!u->Prepared||u->Retired||u->Access.Enabled)return 0;
  UPDATE_CALLBACK cb={callback,argument};
  int ok=Pad2LinuxEspEnableWriteAccess(&u->Original,&u->Config,update_arm,&cb,&u->Access);
  if(!ok)u->LastError=u->Original.Error;return ok;
}

/* Grant sources are minted from this live enabled owner, never supplied by a
 * worker packet. The child is paused before mounting while its namespace is
 * journaled and the exclusive partition claim is deliberately released. */
int Pad2UpdateCreateWorker(void *opaque,int socket,const char *mode,const char *root,const char *session,unsigned timeout){
  UPDATE*u=opaque;if(!update_owner(u)||u->Role!=1||u->Retired||!u->Access.Enabled||u->Supervisor||u->Release.Verified)return 0;
  PAD2_LINUX_ESP_CONTEXT*c=&u->Original;if(!Pad2LinuxEspRevalidate(c))return 0;
  PAD2_SUPERVISOR_MOUNT grant={.Source=-1,.Target=-1,.Device=c->PartitionStat.st_rdev};strcpy(grant.Path,u->Target);
  grant.Source=open(c->PartitionNode,O_PATH|O_CLOEXEC|O_NOFOLLOW);grant.Target=open(u->Target,O_PATH|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
  if(grant.Source<0||grant.Target<0)goto failed;
  if(!Pad2LinuxEspNodeSame(c,c->PartitionNode,grant.Source,&c->PartitionStat))goto failed;
  u->Supervisor=Pad2SupervisorCreateEx(socket,mode,root,session,timeout,&grant,&u->Profile);
  close(grant.Source);close(grant.Target);
  if(!u->Supervisor)return update_error(u,c,"owned namespace creation failed",errno);
  u->Reaped=0;
  return 1;
failed:
  if(grant.Source>=0)close(grant.Source);if(grant.Target>=0)close(grant.Target);
  if(!c->Failed)update_error(u,c,"owned mount grant unavailable",errno);return 0;
}
int Pad2UpdateReleaseClaim(void *opaque,PAD2_UPDATE_ARM callback,void *argument){
  UPDATE*u=opaque;if(!update_owner(u)||u->Role!=1||u->Retired||!u->Supervisor||u->Supervisor->MountPhase)return 0;
  UPDATE_CALLBACK cb={callback,argument};int ok=Pad2LinuxEspReleaseForWritableMount(&u->Original,&u->Access,update_arm,&cb,&u->Release);
  if(!ok)u->LastError=u->Original.Error;return ok;
}
int Pad2UpdateMount(void *opaque){
  UPDATE*u=opaque;if(!update_owner(u)||u->Role!=1||u->Retired||!u->Release.Verified||!u->Supervisor)return 0;
  if(!Pad2LinuxEspRevalidate(&u->Original))return 0;
  if(!Pad2SupervisorResume(u->Supervisor)||!Pad2SupervisorObserveMount(u->Supervisor))return update_error(u,&u->Original,"owned writable mount failed or unverified; may have taken effect",errno);
  if(!Pad2LinuxEspRevalidate(&u->Original))return 0;
  u->MountCreated=1;return 1;
}
int Pad2UpdateWorkerHandle(void *opaque){UPDATE*u=opaque;return update_owner(u)&&u->Supervisor?Pad2SupervisorHandle(u->Supervisor):-1;}
int Pad2UpdateMountHandle(void *opaque){
  UPDATE*u=opaque;if(!update_owner(u)||u->Role!=1||u->Retired||!u->MountCreated||!u->Supervisor||u->Supervisor->MountFd<0||!Pad2LinuxEspRevalidate(&u->Original))return -1;
  return u->Supervisor->MountFd; /* Borrowed; caller duplicates and closes it. */
}
int Pad2UpdateRunWorker(void *opaque){
  UPDATE*u=opaque;return update_owner(u)&&u->Role==1&&!u->Retired&&u->MountCreated&&u->Supervisor&&Pad2LinuxEspRevalidate(&u->Original)&&Pad2SupervisorResume(u->Supervisor);
}
int Pad2UpdateFinishWorker(void *opaque,int terminate,int *report){
  UPDATE*u=opaque;if(!update_owner(u)||!u->Supervisor)return 0;
  if(!Pad2SupervisorFinish(u->Supervisor,terminate,report))return 0;
  u->Supervisor=NULL;u->Reaped=1;return 1;
}

/* Original errors are never cleared. A failed/busy derived binding is closed
 * only to permit another explicit cleanup attempt from the retained original. */
int Pad2UpdateCleanupClaim(void *opaque){
  UPDATE*u=opaque;if(!update_owner(u)||u->Supervisor||u->Role!=1)return 0;
  PAD2_LINUX_ESP_CONTEXT*c=&u->Original;int ro=-1;
  if(ioctl(c->PartitionFd,BLKROGET,&ro)||(ro!=0&&ro!=1))return 0;
  Pad2LinuxEspRecoveryClose(&u->Cleanup);Pad2LinuxEspRecoveryInit(&u->Cleanup);
  int ok;
  if(c->Failed)ok=Pad2LinuxEspRecoveryOpen(c,ro,&u->Cleanup);
  else if(c->CleanupSource)ok=Pad2LinuxEspContinueNormalCleanup(c,ro,&u->Cleanup);
  else ok=Pad2LinuxEspEndPublication(c,&u->Cleanup);
  u->Retired=1;
  if(!ok){u->LastError=u->Cleanup.Context.Error;return 0;}
  Pad2LinuxEspClose(c);u->Role=2;return 1;
}
int Pad2UpdateRestore(void *opaque){
  UPDATE*u=opaque;if(!update_owner(u)||u->Role!=2||u->Supervisor)return 0;
  PAD2_LINUX_ESP_CONTEXT*c=&u->Cleanup.Context;PAD2_ESP_PROTECTION_RESULT protection;
  if(c->ExpectedReadOnly==0&&!Pad2LinuxEspProtectClaimed(c,&protection)){u->LastError=c->Error;return 0;}
  if(!Pad2LinuxEspRecoveryRestoreMount(&u->Cleanup,&u->Config,&u->Restored)){u->LastError=u->Restored.Error;return 0;}
  u->Role=3;return 1;
}
/* Observation data only, never a successful callback or write permit. */
int Pad2UpdateState(void *opaque,int *values,uint64_t *ids){
  UPDATE*u=opaque;if(!update_owner(u)||!values||!ids)return 0;
  PAD2_LINUX_ESP_CONTEXT*c=u->Role==1?&u->Original:&u->Cleanup.Context;int ro=-1;
  (void)ioctl(c->PartitionFd,BLKROGET,&ro);int valid=c->Ready&&!c->Failed&&Pad2LinuxEspRevalidate(c);struct stat ns={0};
  if(u->Supervisor)(void)fstat(u->Supervisor->NamespaceFd,&ns);
  if(!valid&&c->Failed&&u->LastError.Code==Pad2LinuxEspNoError)u->LastError=c->Error;
  int data[20]={u->Role,u->Original.Failed,ro,c->PartitionClaim,c->Ready,valid,(int)u->LastError.Code,u->LastError.SystemError,u->Cleanup.Context.Ready,u->Access.Enabled,u->Release.Verified,u->Supervisor?u->Supervisor->MountPhase:-1,u->Supervisor&&u->Supervisor->MountFd>=0,u->Reaped,u->Restored.Health.Completed,u->Restored.Verified,u->Prepared,u->Retired,u->Access.Health.Completed,u->Release.IntentAcknowledged};
  memcpy(values,data,sizeof(data));ids[0]=c->PartitionStat.st_rdev;ids[1]=c->DiskSequence;ids[2]=ns.st_ino;ids[3]=c->Expected.BlockCount;return 1;
}
const char *Pad2UpdateError(void *opaque){UPDATE*u=opaque;return u&&u->LastError.Message?u->LastError.Message:"native update action refused";}
int Pad2UpdateClose(void *opaque,int abandon){
  UPDATE*u=opaque;if(!update_owner(u)||u->Supervisor)return 0;
  PAD2_LINUX_ESP_CONTEXT*c=u->Role==1?&u->Original:&u->Cleanup.Context;int ro=-1;
  if(!abandon&&(ioctl(c->PartitionFd,BLKROGET,&ro)||ro!=1))return 0;
  Pad2LinuxEspRecoveryClose(&u->Cleanup);Pad2LinuxEspClose(&u->Original);
  if(u->Profile.Interpreter>=0)close(u->Profile.Interpreter);if(u->Profile.Script>=0)close(u->Profile.Script);
  u->Closed=1;free(u);return 1;
}

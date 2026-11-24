/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * VM-only recovery binding tests. Fixture-only protection toggles and one
 * writable mount without payload writes. Never invoke on physical storage.
 */
#define _GNU_SOURCE
#include <assert.h>
#include <sys/mount.h>
#include "../Pad2LinuxEspContext.h"
static unsigned FailAllocation,AllocationCalls;
static void *RecoveryCalloc(size_t count,size_t bytes){
  ++AllocationCalls;if(FailAllocation&&AllocationCalls==FailAllocation){errno=ENOMEM;return NULL;}return calloc(count,bytes);
}
#define calloc RecoveryCalloc
#include "../Pad2LinuxEspRecovery.h"
#undef calloc
#include "../Pad2LinuxEspHealth.h"
static unsigned Cases;
static char Parent[PATH_MAX];
static PAD2_ESP_IDENTITY Expected={.BlockBytes=4096,.DiskLastBlock=133153,
  .PartitionNumber=1,.FirstBlock=2048,.BlockCount=131072,
  .DiskGuid={0xca,0x12,0xb0,0xc8,0x13,0xb2,0x5d,0x4a,0x96,0xd1,0x5f,0x80,0xd8,0xbb,0xd4,0xea},
  .PartitionGuid={0xa4,0xc0,0xac,0x38,0x83,0xfc,0x7b,0x4c,0xa1,0xa0,0x54,0xab,0xbf,0x68,0x38,0x19}};
static void passed(const char*s){++Cases;printf("PAD2 RECOVERY CASE %s\n",s);fflush(stdout);}
static unsigned fds(void){DIR*d=opendir("/proc/self/fd");assert(d);unsigned n=0;struct dirent*e;while((e=readdir(d)))if(e->d_name[0]!='.')++n;closedir(d);return n;}
static int ro(int fd){int v=-1;assert(!ioctl(fd,BLKROGET,&v));return v;}
static void protect(int fd,int v){assert(!ioctl(fd,BLKROSET,&v)&&ro(fd)==v);}
static void held(void){int fd=open("/dev/vda",O_RDONLY|O_CLOEXEC);assert(fd>=0);assert(flock(fd,LOCK_SH|LOCK_NB)<0&&errno==EWOULDBLOCK);close(fd);}
static void original(const PAD2_LINUX_ESP_CONTEXT *c,const PAD2_LINUX_ESP_CONTEXT *snapshot){assert(!memcmp(c,snapshot,sizeof(*c)));held();}
static void fail(PAD2_LINUX_ESP_CONTEXT*c){Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"controlled original failure",EIO);}
static void open_owner(PAD2_LINUX_ESP_CONTEXT*c,int claim,int readonly){Pad2LinuxEspInit(c);assert(Pad2LinuxEspOpenExpectedProtection(c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspExclusiveOwner,claim,readonly));}
int main(int argc,char**argv){
  assert(argc==3);char model[64]={0},serial[64]={0};int fd=open("/proc/device-tree/model",O_RDONLY);assert(fd>=0&&read(fd,model,63)>0);close(fd);assert(!strcmp(model,"linux,dummy-virt"));
  fd=open("/sys/block/vda/serial",O_RDONLY);assert(fd>=0);ssize_t n=read(fd,serial,63);close(fd);size_t len=strlen("PAD2_IDENTITY_ONLY");assert((n==(ssize_t)len||(n==(ssize_t)len+1&&serial[n-1]=='\n'))&&!memcmp(serial,"PAD2_IDENTITY_ONLY",len));assert(realpath("/sys/class/block/vda",Parent));
  int disk=open("/dev/vda",O_RDONLY|O_CLOEXEC),part=open("/dev/vda1",O_RDONLY|O_CLOEXEC);assert(disk>=0&&part>=0);protect(disk,0);protect(part,1);
  PAD2_LINUX_ESP_CONTEXT c,snapshot;PAD2_LINUX_ESP_RECOVERY r,nested;PAD2_ESP_PROTECTION_RESULT protection;
  open_owner(&c,1,1);snapshot=c;Pad2LinuxEspRecoveryInit(&r);assert(!Pad2LinuxEspRecoveryOpen(&c,1,&r));original(&c,&snapshot);Pad2LinuxEspRecoveryClose(&r);Pad2LinuxEspClose(&c);passed("healthy-context-cannot-be-repurposed-as-recovery");
  Pad2LinuxEspInit(&c);assert(Pad2LinuxEspOpen(&c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspSharedObserver,0));fail(&c);PAD2_LINUX_ESP_ERROR old=c.Error;Pad2LinuxEspRecoveryInit(&r);assert(!Pad2LinuxEspRecoveryOpen(&c,1,&r)&&!memcmp(&old,&c.Error,sizeof(old)));Pad2LinuxEspRecoveryClose(&r);Pad2LinuxEspClose(&c);passed("failed-shared-observer-has-no-recovery-authority");
  Pad2LinuxEspRecoveryInit(&r);assert(!Pad2LinuxEspRecoveryOpen(&c,1,&r));Pad2LinuxEspRecoveryClose(&r);passed("closed-owner-refused");
  open_owner(&c,1,1);fail(&c);snapshot=c;unsigned baseline=fds();Pad2LinuxEspRecoveryInit(&r);assert(Pad2LinuxEspRecoveryOpen(&c,1,&r));assert(r.Context.RecoveryOnly&&r.Context.PartitionClaim&&r.Context.ParentFd!=c.ParentFd&&r.Context.PartitionFd!=c.PartitionFd);original(&c,&snapshot);
  PAD2_LINUX_ESP_HEALTH_CONFIG config={"/mount-guard.py",argv[1],"/fsck.fat",argv[2],"/boot"};PAD2_LINUX_ESP_HEALTH_RESULT health;assert(Pad2LinuxEspHealth(&r.Context,&config,&health)&&health.Completed);assert(!memcmp(&r.OriginalError,&c.Error,sizeof(c.Error)));original(&c,&snapshot);
  Pad2LinuxEspRecoveryClose(&r);assert(fds()==baseline);fd=open("/dev/vda1",O_RDONLY|O_EXCL|O_CLOEXEC);assert(fd<0&&errno==EBUSY);original(&c,&snapshot);assert(!Pad2LinuxEspRevalidate(&c));Pad2LinuxEspClose(&c);passed("recovery-health-under-duplicated-claim-preserves-original-error-and-owner");
  protect(part,0);open_owner(&c,1,0);fail(&c);snapshot=c;Pad2LinuxEspRecoveryInit(&r);assert(Pad2LinuxEspRecoveryOpen(&c,0,&r));assert(Pad2LinuxEspProtectClaimed(&r.Context,&protection)&&protection.MutationAttempted&&ro(part)==1&&ro(disk)==0);original(&c,&snapshot);Pad2LinuxEspRecoveryClose(&r);Pad2LinuxEspClose(&c);passed("claimed-unprotected-owner-can-tighten-protection-without-resetting-original");
  open_owner(&c,0,1);protect(part,0);assert(!Pad2LinuxEspRevalidate(&c)&&c.Error.Code==Pad2LinuxEspProtectionError);snapshot=c;Pad2LinuxEspRecoveryInit(&r);assert(Pad2LinuxEspRecoveryOpen(&c,0,&r));assert(Pad2LinuxEspProtectClaimed(&r.Context,&protection)&&ro(part)==1);original(&c,&snapshot);Pad2LinuxEspRecoveryClose(&r);Pad2LinuxEspClose(&c);passed("unexpected-protection-loss-rebound-under-same-parent-owner");
  open_owner(&c,0,1);fail(&c);snapshot=c;Pad2LinuxEspRecoveryInit(&r);assert(!Pad2LinuxEspRecoveryOpen(&c,0,&r)&&r.Context.Error.Code==Pad2LinuxEspProtectionError&&ro(part)==1);original(&c,&snapshot);Pad2LinuxEspRecoveryClose(&r);Pad2LinuxEspClose(&c);passed("wrong-current-protection-expectation-refused");
  protect(part,0);open_owner(&c,0,0);assert(!mount("/dev/vda1","/boot","vfat",MS_NOSUID|MS_NODEV|MS_NOEXEC,NULL));fail(&c);snapshot=c;Pad2LinuxEspRecoveryInit(&r);assert(!Pad2LinuxEspRecoveryOpen(&c,0,&r)&&r.Context.Error.SystemError==EBUSY&&ro(part)==0);original(&c,&snapshot);Pad2LinuxEspRecoveryClose(&r);assert(!umount("/boot"));Pad2LinuxEspRecoveryInit(&r);assert(Pad2LinuxEspRecoveryOpen(&c,0,&r)&&Pad2LinuxEspProtectClaimed(&r.Context,&protection));original(&c,&snapshot);Pad2LinuxEspRecoveryClose(&r);Pad2LinuxEspClose(&c);passed("busy-writable-mount-refused-until-fixture-cleanly-unmounts");
  open_owner(&c,0,1);fail(&c);snapshot=c;struct stat node;assert(!lstat("/dev/vda1",&node));assert(!rename("/dev/vda1","/dev/pad2-recovery-original"));assert(!mknod("/dev/vda1",node.st_mode,node.st_rdev));Pad2LinuxEspRecoveryInit(&r);assert(!Pad2LinuxEspRecoveryOpen(&c,1,&r)&&r.Context.Error.Code==Pad2LinuxEspBindingError);original(&c,&snapshot);Pad2LinuxEspRecoveryClose(&r);assert(!unlink("/dev/vda1")&&!rename("/dev/pad2-recovery-original","/dev/vda1"));Pad2LinuxEspClose(&c);passed("replacement-node-with-same-device-number-refused");
  open_owner(&c,0,1);fail(&c);++c.DiskSequence;snapshot=c;Pad2LinuxEspRecoveryInit(&r);assert(!Pad2LinuxEspRecoveryOpen(&c,1,&r)&&r.Context.Error.Code==Pad2LinuxEspBindingError);original(&c,&snapshot);Pad2LinuxEspRecoveryClose(&r);--c.DiskSequence;Pad2LinuxEspClose(&c);passed("original-boot-disk-sequence-is-not-refreshed-away");
  open_owner(&c,0,1);fail(&c);c.Expected.PartitionGuid[0]^=1;snapshot=c;Pad2LinuxEspRecoveryInit(&r);assert(!Pad2LinuxEspRecoveryOpen(&c,1,&r)&&r.Context.Error.Code==Pad2LinuxEspGptError);original(&c,&snapshot);Pad2LinuxEspRecoveryClose(&r);c.Expected.PartitionGuid[0]^=1;Pad2LinuxEspClose(&c);passed("enrolled-GPT-identity-is-rechecked");
  open_owner(&c,0,1);fail(&c);snapshot=c;Pad2LinuxEspRecoveryInit(&r);assert(Pad2LinuxEspRecoveryOpen(&c,1,&r));assert(!Pad2LinuxEspSetPartitionClaim(&r.Context,0)&&r.Context.PartitionClaim&&r.Context.Failed);original(&c,&snapshot);passed("cleanup-role-cannot-release-claim-for-another-mount");
  Pad2LinuxEspRecoveryInit(&nested);assert(!Pad2LinuxEspRecoveryOpen(&r.Context,1,&nested));Pad2LinuxEspRecoveryClose(&nested);original(&c,&snapshot);Pad2LinuxEspRecoveryClose(&r);passed("failed-recovery-binding-cannot-derive-another-recovery-binding");
  Pad2LinuxEspRecoveryInit(&r);assert(!Pad2LinuxEspOpen(&r.Context,"/dev/vda1",Parent,&Expected,Pad2LinuxEspExclusiveOwner,0));Pad2LinuxEspRecoveryClose(&r);original(&c,&snapshot);Pad2LinuxEspClose(&c);passed("ordinary-open-cannot-convert-cleanup-role-into-normal-context");
  open_owner(&c,0,1);fail(&c);Pad2LinuxEspRecoveryInit(&r);assert(Pad2LinuxEspRecoveryOpen(&c,1,&r));old=c.Error;Pad2LinuxEspClose(&c);held();assert(Pad2LinuxEspRevalidate(&r.Context)&&!memcmp(&old,&r.OriginalError,sizeof(old)));Pad2LinuxEspRecoveryClose(&r);passed("derived-owner-reference-survives-original-close-until-cleanup-close");
  open_owner(&c,0,1);fail(&c);snapshot=c;baseline=fds();for(unsigned i=0;i<20;i++){Pad2LinuxEspRecoveryInit(&r);assert(Pad2LinuxEspRecoveryOpen(&c,1,&r));Pad2LinuxEspRecoveryClose(&r);assert(fds()==baseline);original(&c,&snapshot);}passed("twenty-recovery-open-close-cycles-preserve-owner-without-fd-leak");
  for(unsigned failure=1;failure<=2;failure++){FailAllocation=failure;AllocationCalls=0;Pad2LinuxEspRecoveryInit(&r);assert(!Pad2LinuxEspRecoveryOpen(&c,1,&r)&&r.Context.Error.SystemError==ENOMEM&&r.Context.Failed&&!r.Context.OwnsResources&&!r.Context.Before&&!r.Context.After);FailAllocation=0;assert(fds()==baseline);original(&c,&snapshot);Pad2LinuxEspRecoveryClose(&r);}Pad2LinuxEspClose(&c);passed("either-GPT-allocation-failure-closes-only-derived-resources");
  open_owner(&c,0,1);fail(&c);snapshot=c;Pad2LinuxEspRecoveryInit(&r);assert(Pad2LinuxEspRecoveryOpen(&c,1,&r));assert(!Pad2LinuxEspRecoveryOpen(&c,1,&r)&&r.Context.Failed&&r.Context.Ready);held();Pad2LinuxEspRecoveryClose(&r);original(&c,&snapshot);Pad2LinuxEspClose(&c);passed("active-recovery-cannot-be-reopened-or-have-resources-overwritten");
  protect(part,1);protect(disk,1);close(part);close(disk);assert(Cases==18);
  puts("PAD2_RECOVERY_BINDING_RESULT {\"status\":\"PASS\",\"cases\":18,\"scope\":\"VM-only retained-owner recovery binding and real health; fixture flags and one RW mount restored, no payload writes or updater activation\"}");return 0;
}

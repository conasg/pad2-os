/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * VM-only actual read-only mount restoration and controlled syscall faults.
 * Fixture setup toggles protection; code under test never enables writes.
 */
#define _GNU_SOURCE
#include <assert.h>
#include <sys/mount.h>
#include "../Pad2LinuxEspRecovery.h"
#include "../Pad2LinuxEspHealth.h"
static unsigned Fault;
static int TestMount(const char*s,const char*t,const char*f,unsigned long flags,const void*d){
  if(Fault==1){errno=EPERM;return -1;}
  int rc=mount(s,t,f,Fault==3?flags&~MS_NOEXEC:flags,d);
  if(!rc&&Fault==2){errno=EIO;return -1;}return rc;
}
#define mount(s,t,f,flags,d) TestMount((s),(t),(f),(flags),(d))
#include "../Pad2LinuxEspRestore.h"
#undef mount
static unsigned Cases;
static char Parent[PATH_MAX];
static int Disk,Part;
static PAD2_ESP_IDENTITY Expected={.BlockBytes=4096,.DiskLastBlock=133153,
  .PartitionNumber=1,.FirstBlock=2048,.BlockCount=131072,
  .DiskGuid={0xca,0x12,0xb0,0xc8,0x13,0xb2,0x5d,0x4a,0x96,0xd1,0x5f,0x80,0xd8,0xbb,0xd4,0xea},
  .PartitionGuid={0xa4,0xc0,0xac,0x38,0x83,0xfc,0x7b,0x4c,0xa1,0xa0,0x54,0xab,0xbf,0x68,0x38,0x19}};
static void passed(const char*s){++Cases;printf("PAD2 RESTORE CASE %s\n",s);fflush(stdout);}
static void protect(int fd,int v){assert(!ioctl(fd,BLKROSET,&v));int actual=-1;assert(!ioctl(fd,BLKROGET,&actual)&&actual==v);}
static void held(void){int fd=open("/dev/vda",O_RDONLY|O_CLOEXEC);assert(fd>=0);assert(flock(fd,LOCK_SH|LOCK_NB)<0&&errno==EWOULDBLOCK);close(fd);}
static int mounted(void){struct stat path,part;assert(!stat("/boot",&path)&&!fstat(Part,&part));return path.st_dev==part.st_rdev;}
static void unchanged(PAD2_LINUX_ESP_RECOVERY*r,PAD2_LINUX_ESP_CONTEXT*c){assert(!memcmp(&r->OriginalError,&c->Error,sizeof(c->Error)));held();int one=0;assert(!ioctl(Part,BLKROGET,&one)&&one==1);}
static void setup(PAD2_LINUX_ESP_CONTEXT*c,PAD2_LINUX_ESP_RECOVERY*r,int claim,int readonly){
  protect(Part,readonly);Pad2LinuxEspInit(c);assert(Pad2LinuxEspOpenExpectedProtection(c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspExclusiveOwner,claim,readonly));
  Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"controlled original failure",EIO);Pad2LinuxEspRecoveryInit(r);assert(Pad2LinuxEspRecoveryOpen(c,readonly,r));
}
static void close_contexts(PAD2_LINUX_ESP_CONTEXT*c,PAD2_LINUX_ESP_RECOVERY*r){Pad2LinuxEspRecoveryClose(r);Pad2LinuxEspClose(c);}
int main(int argc,char**argv){
  assert(argc==4);char model[64]={0},serial[64]={0};int fd=open("/proc/device-tree/model",O_RDONLY);assert(fd>=0&&read(fd,model,63)>0);close(fd);assert(!strcmp(model,"linux,dummy-virt"));
  fd=open("/sys/block/vda/serial",O_RDONLY);assert(fd>=0);ssize_t n=read(fd,serial,63);close(fd);size_t len=strlen("PAD2_IDENTITY_ONLY");assert((n==(ssize_t)len||(n==(ssize_t)len+1&&serial[n-1]=='\n'))&&!memcmp(serial,"PAD2_IDENTITY_ONLY",len));assert(realpath("/sys/class/block/vda",Parent));
  Disk=open("/dev/vda",O_RDONLY|O_CLOEXEC);Part=open("/dev/vda1",O_RDONLY|O_CLOEXEC);assert(Disk>=0&&Part>=0);protect(Disk,0);protect(Part,1);
  PAD2_LINUX_ESP_CONTEXT c;PAD2_LINUX_ESP_RECOVERY r;PAD2_LINUX_ESP_RESTORE_RESULT result,again;
  PAD2_LINUX_ESP_HEALTH_CONFIG config={"/mount-guard.py",argv[1],"/fsck.fat",argv[2],"/boot"},changed;
  Pad2LinuxEspInit(&r.Context);assert(Pad2LinuxEspOpen(&r.Context,"/dev/vda1",Parent,&Expected,Pad2LinuxEspExclusiveOwner,1));assert(!Pad2LinuxEspRecoveryRestoreMount(&r,&config,&result)&&!result.Health.Completed&&!result.OwnClaimReferenceReleased&&!result.MountAttempted);held();Pad2LinuxEspRecoveryClose(&r);passed("ordinary-owner-cannot-use-cleanup-mount-route");
  setup(&c,&r,1,0);assert(!Pad2LinuxEspRecoveryRestoreMount(&r,&config,&result)&&r.Context.PartitionClaim&&!result.OwnClaimReferenceReleased&&!result.MountAttempted);held();close_contexts(&c,&r);protect(Part,1);passed("unprotected-target-refused-before-health-or-claim-release");
  setup(&c,&r,0,1);assert(!chmod("/boot",0777));assert(!Pad2LinuxEspRecoveryRestoreMount(&r,&config,&result)&&result.Error.Code==Pad2LinuxEspInputError&&!result.OwnClaimReferenceReleased&&!result.MountAttempted&&!r.Context.Failed&&r.Context.PartitionClaim);assert(!chmod("/boot",0755));unchanged(&r,&c);close_contexts(&c,&r);passed("world-writable-target-refused-without-releasing-claim");
  setup(&c,&r,0,1);changed=config;changed.CheckerSha256="0000000000000000000000000000000000000000000000000000000000000000";assert(!Pad2LinuxEspRecoveryRestoreMount(&r,&changed,&result)&&r.Context.PartitionClaim&&!result.OwnClaimReferenceReleased&&!result.MountAttempted&&r.Context.Failed);unchanged(&r,&c);close_contexts(&c,&r);passed("health-pin-failure-keeps-exclusive-claim");
  setup(&c,&r,1,1);int parent=r.Context.ParentFd;assert(!Pad2LinuxEspRecoveryRestoreMount(&r,&config,&result)&&result.Health.Completed&&result.OwnClaimReferenceReleased&&!result.MountAttempted&&result.Error.SystemError==EBUSY&&!r.Context.Failed&&!r.Context.PartitionClaim);unchanged(&r,&c);Pad2LinuxEspClose(&c);held();assert(Pad2LinuxEspRecoveryReclaim(&r)&&r.Context.PartitionClaim&&r.Context.ParentFd==parent);assert(Pad2LinuxEspRecoveryRestoreMount(&r,&config,&result)&&result.Verified&&mounted()&&r.Context.ParentFd==parent&&!r.Context.PartitionClaim);unchanged(&r,&c);assert(!umount("/boot"));close_contexts(&c,&r);passed("remaining-original-claim-blocks-mount-then-explicit-retirement-and-reclaim-succeed");
  setup(&c,&r,0,1);PAD2_LINUX_ESP_CONTEXT snapshot=c;assert(Pad2LinuxEspRecoveryRestoreMount(&r,&config,&result)&&result.Health.Completed&&result.OwnClaimReferenceReleased&&result.MountAttempted&&result.MountCallSucceeded&&result.Verified&&mounted());assert(!memcmp(&snapshot,&c,sizeof(c)));unchanged(&r,&c);assert(!umount("/boot"));close_contexts(&c,&r);passed("actual-normal-readonly-mount-verified-under-retained-owner");
  setup(&c,&r,0,1);assert(!symlink("/boot","/run/pad2-restore-alias"));changed=config;changed.MountTarget="/run/pad2-restore-alias";assert(!Pad2LinuxEspRecoveryRestoreMount(&r,&changed,&result)&&result.Error.Code==Pad2LinuxEspInputError&&!result.OwnClaimReferenceReleased&&!result.MountAttempted&&r.Context.PartitionClaim);assert(!unlink("/run/pad2-restore-alias"));unchanged(&r,&c);close_contexts(&c,&r);passed("symlink-target-refused-before-release");
  setup(&c,&r,0,1);assert(!mount("tmpfs","/boot","tmpfs",MS_NOSUID|MS_NODEV|MS_NOEXEC,"mode=0755"));assert(!Pad2LinuxEspRecoveryRestoreMount(&r,&config,&result)&&!result.Health.Completed&&!result.OwnClaimReferenceReleased&&!result.MountAttempted&&r.Context.PartitionClaim);assert(!umount("/boot"));unchanged(&r,&c);close_contexts(&c,&r);passed("occupied-target-refused-by-quiescent-health-gate");
  setup(&c,&r,0,1);Fault=1;assert(!Pad2LinuxEspRecoveryRestoreMount(&r,&config,&result)&&result.OwnClaimReferenceReleased&&result.MountAttempted&&!result.MountCallSucceeded&&!result.Verified&&result.Error.SystemError==EPERM&&!r.Context.Failed&&!mounted());Fault=0;unchanged(&r,&c);assert(Pad2LinuxEspRecoveryReclaim(&r)&&Pad2LinuxEspRecoveryRestoreMount(&r,&config,&result)&&result.Verified&&mounted());assert(!umount("/boot"));close_contexts(&c,&r);passed("mount-failure-with-no-effect-remains-distinct-and-can-reclaim-for-retry");
  setup(&c,&r,0,1);Fault=2;assert(!Pad2LinuxEspRecoveryRestoreMount(&r,&config,&result)&&result.MountAttempted&&!result.MountCallSucceeded&&!result.Verified&&result.Error.SystemError==EIO&&mounted());Fault=0;unchanged(&r,&c);assert(!Pad2LinuxEspRecoveryReclaim(&r)&&r.Context.Error.SystemError==EBUSY);assert(!umount("/boot"));close_contexts(&c,&r);passed("mount-error-after-effect-is-not-certified-or-forcibly-unmounted");
  setup(&c,&r,0,1);changed=config;changed.Guard="/reject-normal.py";changed.GuardSha256=argv[3];assert(!Pad2LinuxEspRecoveryRestoreMount(&r,&changed,&result)&&result.Health.Completed&&result.MountAttempted&&result.MountCallSucceeded&&!result.Verified&&mounted()&&r.Context.Failed);unchanged(&r,&c);assert(!umount("/boot"));close_contexts(&c,&r);passed("post-mount-topology-guard-refusal-is-not-restoration-success");
  setup(&c,&r,0,1);Fault=3;assert(!Pad2LinuxEspRecoveryRestoreMount(&r,&config,&result)&&result.MountCallSucceeded&&!result.Verified&&result.Error.Code==Pad2LinuxEspBindingError&&mounted());Fault=0;unchanged(&r,&c);assert(!umount("/boot"));close_contexts(&c,&r);passed("readonly-mount-with-missing-noexec-policy-is-refused");
  setup(&c,&r,0,1);assert(Pad2LinuxEspRecoveryRestoreMount(&r,&config,&result)&&result.Verified);assert(!Pad2LinuxEspRecoveryRestoreMount(&r,&config,&again)&&!again.MountAttempted&&!again.Verified&&mounted()&&!r.Context.Failed);unchanged(&r,&c);assert(!umount("/boot"));close_contexts(&c,&r);passed("completed-mount-cannot-be-stacked-by-repeating-restore");
  protect(Part,1);protect(Disk,1);close(Part);close(Disk);assert(Cases==13);
  puts("PAD2_RESTORE_MOUNT_RESULT {\"status\":\"PASS\",\"cases\":13,\"scope\":\"VM-only health-gated cleanup claim release and actual read-only mount verification; controlled before/after-effect mount errors; no write enable or publication\"}");return 0;
}

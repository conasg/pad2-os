/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * VM-only health/claim qualification. Only the fixture changes/restores kernel
 * read-only flags; API under test never changes protection or writes data.
 */
#define _GNU_SOURCE
#include <assert.h>
#include <stddef.h>
#include <sys/prctl.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include "../Pad2LinuxEspHealth.h"
static unsigned Cases;
static char Parent[PATH_MAX];
static PAD2_ESP_IDENTITY Expected={.BlockBytes=4096,.DiskLastBlock=133153,.PartitionNumber=1,.FirstBlock=2048,.BlockCount=131072,
  .DiskGuid={0xca,0x12,0xb0,0xc8,0x13,0xb2,0x5d,0x4a,0x96,0xd1,0x5f,0x80,0xd8,0xbb,0xd4,0xea},
  .PartitionGuid={0xa4,0xc0,0xac,0x38,0x83,0xfc,0x7b,0x4c,0xa1,0xa0,0x54,0xab,0xbf,0x68,0x38,0x19}};
static void passed(const char *name){++Cases;printf("PAD2 CONTEXT HEALTH CASE %s\n",name);fflush(stdout);}
static unsigned descriptors(void){DIR*d=opendir("/proc/self/fd");assert(d);unsigned n=0;struct dirent*e;while((e=readdir(d)))if(strcmp(e->d_name,".")&&strcmp(e->d_name,".."))++n;closedir(d);return n;}
static void protect(int fd,int value){assert(ioctl(fd,BLKROSET,&value)==0);int actual=-1;assert(ioctl(fd,BLKROGET,&actual)==0&&actual==value);}
static void owned(void){int fd=open("/dev/vda",O_RDONLY|O_CLOEXEC);assert(fd>=0);assert(flock(fd,LOCK_SH|LOCK_NB)<0&&errno==EWOULDBLOCK);close(fd);}
static void start(PAD2_LINUX_ESP_CONTEXT*c,int claim){Pad2LinuxEspInit(c);assert(Pad2LinuxEspOpen(c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspExclusiveOwner,claim));}
static int execute(char*const args[]){pid_t child=fork();assert(child>=0);if(!child){execv(args[0],args);_exit(127);}int status;while(waitpid(child,&status,0)<0)assert(errno==EINTR);assert(WIFEXITED(status));return WEXITSTATUS(status);}
static void no_children(void){int status;assert(waitpid(-1,&status,WNOHANG)<0&&errno==ECHILD);}
static void deny_pidfd_open(void){struct sock_filter filter[]={BPF_STMT(BPF_LD|BPF_W|BPF_ABS,offsetof(struct seccomp_data,nr)),BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,SYS_pidfd_open,0,1),BPF_STMT(BPF_RET|BPF_K,SECCOMP_RET_ERRNO|ENOSYS),BPF_STMT(BPF_RET|BPF_K,SECCOMP_RET_ALLOW)};struct sock_fprog program={.len=(unsigned short)(sizeof(filter)/sizeof(filter[0])),.filter=filter};assert(prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0)==0);assert(prctl(PR_SET_SECCOMP,SECCOMP_MODE_FILTER,&program)==0);}
int main(int argc,char**argv){
  assert(argc==6);char model[128]={0},serial[128]={0};int fd=open("/proc/device-tree/model",O_RDONLY);assert(fd>=0&&read(fd,model,sizeof(model)-1)>0);close(fd);assert(!strcmp(model,"linux,dummy-virt"));
  fd=open("/sys/block/vda/serial",O_RDONLY);assert(fd>=0);ssize_t n=read(fd,serial,sizeof(serial)-1);close(fd);size_t length=strlen("PAD2_IDENTITY_ONLY");assert((n==(ssize_t)length||(n==(ssize_t)length+1&&serial[n-1]=='\n'))&&!memcmp(serial,"PAD2_IDENTITY_ONLY",length));assert(realpath("/sys/class/block/vda",Parent));
  int fixture_parent=open("/dev/vda",O_RDONLY|O_CLOEXEC);assert(fixture_parent>=0);
  /* Fixture-only setup: reproduce the live policy's parent RW / ESP RO shape.
   * The parent flag is restored before this guarded test exits normally. */
  protect(fixture_parent,0);unsigned baseline=descriptors();
  PAD2_LINUX_ESP_CONTEXT c;PAD2_LINUX_ESP_HEALTH_RESULT result;
  PAD2_LINUX_ESP_HEALTH_CONFIG good={"/mount-guard.py",argv[1],"/fsck.fat",argv[2],"/boot"},config;
  start(&c,1);int parent_fd=c.ParentFd;
  assert(Pad2LinuxEspHealth(&c,&good,&result)&&result.Completed&&result.Phase==Pad2HealthComplete&&result.ChildExitValid&&result.ChildExit==0&&result.VolumeHashesMatch);
  owned();no_children();passed("complete-health-returns-under-retained-exclusive-owner");
  int previous=c.PartitionFd;assert(Pad2LinuxEspSetPartitionClaim(&c,0)&&c.ParentFd==parent_fd&&!c.PartitionClaim);assert(fcntl(previous,F_GETFD)<0&&errno==EBADF);owned();
  char*mount[]={"/bin/mount","-t","vfat","-o","ro","/dev/vda1","/boot",NULL};char*unmount[]={"/bin/umount","/boot",NULL};
  assert(execute(mount)==0&&Pad2LinuxEspRevalidate(&c));owned();passed("release-claim-allows-readonly-mount-with-parent-owner-retained");
  int retained=c.PartitionFd;assert(!Pad2LinuxEspSetPartitionClaim(&c,1)&&c.Error.SystemError==EBUSY&&c.Error.Code==Pad2LinuxEspLockError&&c.PartitionFd==retained&&!c.PartitionClaim);owned();assert(execute(unmount)==0);assert(!Pad2LinuxEspRevalidate(&c));Pad2LinuxEspClose(&c);assert(descriptors()==baseline);passed("mounted-claim-failure-is-sticky-and-retains-owner-for-cleanup");
  start(&c,0);parent_fd=c.ParentFd;
  for(unsigned i=0;i<5;i++){assert(Pad2LinuxEspSetPartitionClaim(&c,1)&&c.PartitionClaim&&c.ParentFd==parent_fd);owned();assert(Pad2LinuxEspSetPartitionClaim(&c,0)&&!c.PartitionClaim&&c.ParentFd==parent_fd);owned();}
  Pad2LinuxEspClose(&c);assert(descriptors()==baseline);passed("five-acquire-release-cycles-preserve-parent-owner-without-fd-leaks");
  Pad2LinuxEspInit(&c);assert(Pad2LinuxEspOpen(&c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspSharedObserver,1));assert(!Pad2LinuxEspSetPartitionClaim(&c,0)&&c.Error.Code==Pad2LinuxEspStateError&&c.PartitionClaim);Pad2LinuxEspClose(&c);assert(descriptors()==baseline);passed("shared-observer-cannot-release-health-claim");
  start(&c,0);assert(!Pad2LinuxEspHealth(&c,&good,&result)&&!result.Completed&&c.Failed);owned();Pad2LinuxEspClose(&c);assert(descriptors()==baseline);passed("health-refuses-missing-claim-with-returned-error");
  static const char zero_sha[]="0000000000000000000000000000000000000000000000000000000000000000";
  for(unsigned i=0;i<20;i++){start(&c,1);unsigned active=descriptors();config=good;config.CheckerSha256=zero_sha;assert(!Pad2LinuxEspHealth(&c,&config,&result)&&result.Phase==Pad2HealthPinHelpers&&c.Error.Code==Pad2LinuxEspHealthError&&!result.Completed);assert(descriptors()==active);owned();Pad2LinuxEspClose(&c);assert(descriptors()==baseline);}
  passed("twenty-hash-refusals-close-helper-resources-and-return-with-owner-held");
  start(&c,1);config=good;config.Checker=good.Guard;config.CheckerSha256=good.GuardSha256;assert(!Pad2LinuxEspHealth(&c,&config,&result)&&strstr(c.Error.Message,"ELF")&&result.Phase==Pad2HealthPinHelpers);owned();Pad2LinuxEspClose(&c);assert(descriptors()==baseline);passed("trusted-non-ELF-checker-refused-without-process-exit");
  start(&c,1);config=good;config.Checker="/bad-checker";config.CheckerSha256=argv[3];assert(!Pad2LinuxEspHealth(&c,&config,&result)&&result.ChildExitValid&&result.ChildExit==4&&result.VolumeHashesMatch&&!result.Completed);owned();no_children();Pad2LinuxEspClose(&c);assert(descriptors()==baseline);passed("checker-error-four-returned-after-unchanged-volume-and-cleanup");
  start(&c,1);struct sigaction saved,ignored={0};ignored.sa_handler=SIG_IGN;sigemptyset(&ignored.sa_mask);assert(sigaction(SIGCHLD,&ignored,&saved)==0);int accepted=Pad2LinuxEspHealth(&c,&good,&result);assert(sigaction(SIGCHLD,&saved,NULL)==0);assert(!accepted&&strstr(c.Error.Message,"SIGCHLD")&&result.Phase==Pad2HealthMountBefore);owned();Pad2LinuxEspClose(&c);assert(descriptors()==baseline);no_children();passed("unowned-child-reaping-policy-refused-before-fork");
  pid_t child=fork();assert(child>=0);
  if(!child){deny_pidfd_open();start(&c,1);config=good;config.Guard="/exec-witness.py";config.GuardSha256=argv[5];assert(!Pad2LinuxEspHealth(&c,&config,&result)&&c.Error.SystemError==ENOSYS&&strstr(c.Error.Message,"pidfd")&&result.Phase==Pad2HealthMountBefore);assert(access("/run/pidfd-gate-executed",F_OK)<0&&errno==ENOENT);no_children();owned();Pad2LinuxEspClose(&c);_exit(0);}
  int status;assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0);assert(descriptors()==baseline);passed("missing-pidfd-cancels-child-before-helper-exec-and-reaps-it");
  start(&c,1);int zero=0,one=1;assert(ioctl(c.PartitionFd,BLKROSET,&zero)==0);accepted=Pad2LinuxEspRevalidate(&c);assert(ioctl(c.PartitionFd,BLKROSET,&one)==0);assert(!accepted&&c.Error.Code==Pad2LinuxEspProtectionError&&!Pad2LinuxEspRevalidate(&c));owned();Pad2LinuxEspClose(&c);assert(descriptors()==baseline);passed("real-protection-change-invalidates-context-and-remains-sticky-after-fixture-restores-it");
  start(&c,1);config=good;config.Checker="/slow-checker";config.CheckerSha256=argv[4];double before=0,after=0;assert(Pad2HealthTime(&c,&before));assert(!Pad2LinuxEspHealth(&c,&config,&result));assert(Pad2HealthTime(&c,&after));assert(result.TimedOut&&!result.ChildExitValid&&!result.Completed&&result.Phase==Pad2HealthChecker&&after-before>=60&&after-before<110);owned();no_children();Pad2LinuxEspClose(&c);assert(descriptors()==baseline);printf("PAD2 CONTEXT TIMEOUT SECONDS %.3f\n",after-before);passed("real-sixty-second-timeout-stops-and-reaps-only-owned-checker");
  protect(fixture_parent,1);close(fixture_parent);
  printf("PAD2_CONTEXT_HEALTH_RESULT {\"status\":\"PASS\",\"cases\":%u,\"scope\":\"VM-only returned health and claim transitions; fixture restores parent/partition protection; no block data writes or full updater\"}\n",Cases);return 0;
}

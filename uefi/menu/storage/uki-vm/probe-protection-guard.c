/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * VM-only executable for the reusable guard and explicit observation policy.
 * Fixture setup can clear/restore flags; guard under test only sets RO to 1.
 */
#define _GNU_SOURCE
#include <assert.h>
#include <sys/wait.h>
#include "../Pad2LinuxEspProtection.h"
#include "../Pad2LinuxEspHealth.h"
static unsigned Cases;
static char Parent[PATH_MAX];
static PAD2_ESP_IDENTITY Expected={.BlockBytes=4096,.DiskLastBlock=133153,.PartitionNumber=1,.FirstBlock=2048,.BlockCount=131072,
  .DiskGuid={0xca,0x12,0xb0,0xc8,0x13,0xb2,0x5d,0x4a,0x96,0xd1,0x5f,0x80,0xd8,0xbb,0xd4,0xea},
  .PartitionGuid={0xa4,0xc0,0xac,0x38,0x83,0xfc,0x7b,0x4c,0xa1,0xa0,0x54,0xab,0xbf,0x68,0x38,0x19}};
static void passed(const char*n){printf("PAD2 PROTECTION GUARD CASE %s\n",n);fflush(stdout);++Cases;}
static int ro(int fd){int n=-1;assert(ioctl(fd,BLKROGET,&n)==0);return n;}
static void protect(int fd,int n){assert(ioctl(fd,BLKROSET,&n)==0&&ro(fd)==n);}
static unsigned descriptors(void){DIR*d=opendir("/proc/self/fd");assert(d);unsigned n=0;struct dirent*e;while((e=readdir(d)))if(strcmp(e->d_name,".")&&strcmp(e->d_name,".."))++n;closedir(d);return n;}
static void own(void){int fd=open("/dev/vda",O_RDONLY|O_CLOEXEC);assert(fd>=0);assert(flock(fd,LOCK_SH|LOCK_NB)<0&&errno==EWOULDBLOCK);close(fd);}
static int execute(char*const args[]){pid_t p=fork();assert(p>=0);if(!p){execv(args[0],args);_exit(127);}int status;while(waitpid(p,&status,0)<0)assert(errno==EINTR);assert(WIFEXITED(status));return WEXITSTATUS(status);}
int main(int argc,char**argv){
  char model[128]={0},serial[128]={0};int fd=open("/proc/device-tree/model",O_RDONLY);assert(fd>=0&&read(fd,model,sizeof(model)-1)>0);close(fd);assert(!strcmp(model,"linux,dummy-virt"));
  fd=open("/sys/block/vda/serial",O_RDONLY);assert(fd>=0);ssize_t n=read(fd,serial,sizeof(serial)-1);close(fd);size_t length=strlen("PAD2_IDENTITY_ONLY");assert((n==(ssize_t)length||(n==(ssize_t)length+1&&serial[n-1]=='\n'))&&!memcmp(serial,"PAD2_IDENTITY_ONLY",length));assert(realpath("/sys/class/block/vda",Parent));
  PAD2_ESP_PROTECTION_RESULT result;PAD2_ESP_PROTECTION_ACTION action;
  if(argc==2){assert(!strcmp(argv[1],"--event"));action=Pad2LinuxEspProtectionGuard("/dev/vda1",Parent,&Expected,&result);printf("{\"action\":%d,\"identity_verified\":%d,\"mutation_attempted\":%d,\"readonly_observed\":%d,\"claim_held_during_change\":%d,\"error_code\":%d,\"system_error\":%d}\n",action,result.IdentityVerified,result.MutationAttempted,result.ReadOnlyObserved,result.ClaimHeldDuringChange,result.Error.Code,result.Error.SystemError);return 0;}
  assert(argc==1);int parent=open("/dev/vda",O_RDONLY|O_CLOEXEC),part=open("/dev/vda1",O_RDONLY|O_CLOEXEC);assert(parent>=0&&part>=0);protect(parent,0);protect(part,0);unsigned baseline=descriptors();PAD2_LINUX_ESP_CONTEXT c;
  Pad2LinuxEspInit(&c);assert(!Pad2LinuxEspOpen(&c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspExclusiveOwner,0)&&c.Error.Code==Pad2LinuxEspProtectionError);assert(descriptors()==baseline&&ro(part)==0);passed("default-open-still-refuses-unprotected-device");
  Pad2LinuxEspInit(&c);assert(Pad2LinuxEspOpenExpectedProtection(&c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspExclusiveOwner,1,0));assert((fcntl(c.PartitionFd,F_GETFL)&O_ACCMODE)==O_RDONLY&&Pad2LinuxEspRevalidate(&c));own();PAD2_LINUX_ESP_HEALTH_CONFIG config={0};PAD2_LINUX_ESP_HEALTH_RESULT health;assert(!Pad2LinuxEspHealth(&c,&config,&health)&&!health.Completed&&c.Error.Code==Pad2LinuxEspHealthError);own();Pad2LinuxEspClose(&c);assert(ro(part)==0&&descriptors()==baseline);passed("explicit-unprotected-observation-is-readonly-and-cannot-pass-health");
  Pad2LinuxEspInit(&c);assert(Pad2LinuxEspOpenExpectedProtection(&c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspExclusiveOwner,1,0));assert(!Pad2LinuxEspSetPartitionClaim(&c,0)&&c.PartitionClaim&&c.Error.Code==Pad2LinuxEspStateError);own();Pad2LinuxEspClose(&c);assert(ro(part)==0);passed("ordinary-claim-release-refuses-unprotected-policy");
  Pad2LinuxEspInit(&c);assert(Pad2LinuxEspOpenExpectedProtection(&c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspExclusiveOwner,0,0));assert(!Pad2LinuxEspProtectClaimed(&c,&result)&&!result.MutationAttempted&&ro(part)==0);own();Pad2LinuxEspClose(&c);passed("protect-primitive-refuses-missing-kernel-claim");
  Pad2LinuxEspInit(&c);assert(Pad2LinuxEspOpenExpectedProtection(&c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspExclusiveOwner,1,0));assert(Pad2LinuxEspProtectClaimed(&c,&result)&&result.Action==Pad2EspProtectionApplied&&result.IdentityVerified&&result.MutationAttempted&&result.ClaimHeldDuringChange&&result.ReadOnlyObserved==1);assert(c.ExpectedReadOnly==1&&Pad2LinuxEspRevalidate(&c)&&ro(parent)==0);own();Pad2LinuxEspClose(&c);assert(descriptors()==baseline);passed("claimed-primitive-tightens-protection-and-revalidates-under-same-owner");
  for(unsigned i=0;i<10;i++){protect(part,0);action=Pad2LinuxEspProtectionGuard("/dev/vda1",Parent,&Expected,&result);assert(action==Pad2EspProtectionApplied&&result.IdentityVerified&&result.ClaimHeldDuringChange&&ro(part)==1&&ro(parent)==0&&descriptors()==baseline);}passed("ten-guard-applications-have-exact-target-and-no-descriptor-leaks");
  action=Pad2LinuxEspProtectionGuard("/dev/vda1",Parent,&Expected,&result);assert(action==Pad2EspProtectionAlreadyObserved&&result.IdentityVerified&&!result.MutationAttempted&&!result.ClaimHeldDuringChange&&result.ReadOnlyObserved==1);passed("already-protected-is-no-change-observation");
  for(unsigned state=0;state<2;state++){protect(part,(int)state);PAD2_ESP_IDENTITY wrong=Expected;wrong.PartitionGuid[0]^=1;action=Pad2LinuxEspProtectionGuard("/dev/vda1",Parent,&wrong,&result);assert(action==Pad2EspProtectionFailed&&!result.IdentityVerified&&!result.MutationAttempted&&ro(part)==(int)state&&descriptors()==baseline);}passed("wrong-identity-refused-in-both-protection-states-without-change");
  protect(part,0);action=Pad2LinuxEspProtectionGuard("/dev/vda1","/sys/devices/platform",&Expected,&result);assert(action==Pad2EspProtectionFailed&&!result.MutationAttempted&&ro(part)==0);passed("wrong-physical-parent-refused");
  char*mount[]={"/bin/mount","-t","vfat","-o","rw,nosuid,nodev,noexec","/dev/vda1","/boot",NULL};char*unmount[]={"/bin/umount","/boot",NULL};assert(execute(mount)==0);
  action=Pad2LinuxEspProtectionGuard("/dev/vda1",Parent,&Expected,&result);assert(action==Pad2EspProtectionDeferredBusy&&result.IdentityVerified&&!result.MutationAttempted&&result.ReadOnlyObserved==0&&result.Error.SystemError==EBUSY&&ro(part)==0);passed("mounted-writable-device-is-verified-then-deferred-without-changing-flag");
  PAD2_ESP_IDENTITY wrong=Expected;wrong.DiskGuid[0]^=1;action=Pad2LinuxEspProtectionGuard("/dev/vda1",Parent,&wrong,&result);assert(action==Pad2EspProtectionFailed&&!result.IdentityVerified&&!result.MutationAttempted&&ro(part)==0);assert(execute(unmount)==0);passed("busy-device-with-wrong-GPT-is-not-labelled-verified-deferred");
  Pad2LinuxEspInit(&c);assert(!Pad2LinuxEspOpenExpectedProtection(&c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspExclusiveOwner,1,2)&&c.Error.Code==Pad2LinuxEspInputError&&descriptors()==baseline);passed("invalid-protection-policy-refused-before-device-ownership");
  Pad2LinuxEspInit(&c);assert(Pad2LinuxEspOpenExpectedProtection(&c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspExclusiveOwner,1,0));assert(!Pad2LinuxEspOpen(&c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspExclusiveOwner,1));assert(!Pad2LinuxEspProtectClaimed(&c,&result)&&!result.MutationAttempted&&ro(part)==0);own();Pad2LinuxEspClose(&c);passed("failed-context-cannot-be-used-to-set-protection");
  protect(part,1);protect(parent,1);close(part);close(parent);
  printf("PAD2_PROTECTION_GUARD_RESULT {\"status\":\"PASS\",\"cases\":%u,\"scope\":\"VM-only reusable guard; fixture enables/restores flags, guard only tightens protection; no payload writes or installed rule\"}\n",Cases);return 0;
}

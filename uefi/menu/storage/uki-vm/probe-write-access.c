/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * VM-only enrolled write-enable/restore probe. No filesystem payload writes.
 */
#define _GNU_SOURCE
#include <assert.h>
#include <stdarg.h>
#include <sched.h>
#include <sys/mount.h>
#include <stdlib.h>
#include <errno.h>
#include <pthread.h>
static unsigned FailAllocation,AllocationCalls,TrackedCount;
static void *Tracked[8];
static void *AccessCalloc(size_t count,size_t bytes){
 ++AllocationCalls;if(FailAllocation&&AllocationCalls==FailAllocation){errno=ENOMEM;return NULL;}
 void *p=calloc(count,bytes);if(p){assert(TrackedCount<8);Tracked[TrackedCount++]=p;}return p;
}
static void AccessFree(void *p){
 for(unsigned i=0;i<TrackedCount;i++)if(Tracked[i]==p){Tracked[i]=Tracked[--TrackedCount];break;}
 free(p);
}
#define calloc AccessCalloc
#define free AccessFree
#include "../Pad2LinuxEspContext.h"
#undef calloc
#undef free
#include "../Pad2LinuxEspHealth.h"
#include "../Pad2LinuxEspRecovery.h"
#include "../Pad2LinuxEspProtection.h"
static unsigned Fault,SetCalls,Readbacks,ArmCalls,Cases;
static int Armed,Changed;
static int AccessIoctl(int fd,unsigned long request,...) {
  va_list ap;va_start(ap,request);void *arg=va_arg(ap,void *);va_end(ap);
  if(request==BLKROSET && *(int *)arg==0) {
    assert(Armed);++SetCalls;
    if(Fault==1){errno=EIO;return -1;}
    int rc=ioctl(fd,request,arg);if(rc)return rc;Changed=1;
    if(Fault==2){errno=EIO;return -1;}return 0;
  }
  if(request==BLKROGET && Changed) {
    ++Readbacks;
    if(Fault==3){errno=EIO;return -1;}
    if(Fault==4){*(int *)arg=1;return 0;}
    int rc=ioctl(fd,request,arg);
    if(!rc && Fault==5) {
      struct stat st;assert(!lstat("/dev/vda1",&st));
      assert(!rename("/dev/vda1","/dev/pad2-write-original"));
      assert(!mknod("/dev/vda1",st.st_mode,st.st_rdev));
    }
    return rc;
  }
  return ioctl(fd,request,arg);
}
#define ioctl AccessIoctl
#include "../Pad2LinuxEspWriteAccess.h"
#undef ioctl
static int Disk,Part;
static char Parent[PATH_MAX];
static PAD2_ESP_IDENTITY Expected={.BlockBytes=4096,.DiskLastBlock=133153,
 .PartitionNumber=1,.FirstBlock=2048,.BlockCount=131072,
 .DiskGuid={0xca,0x12,0xb0,0xc8,0x13,0xb2,0x5d,0x4a,0x96,0xd1,0x5f,0x80,0xd8,0xbb,0xd4,0xea},
 .PartitionGuid={0xa4,0xc0,0xac,0x38,0x83,0xfc,0x7b,0x4c,0xa1,0xa0,0x54,0xab,0xbf,0x68,0x38,0x19}};
static PAD2_LINUX_ESP_WRITE_RESULT Result;
static int ro(void){int value=-1;assert(!ioctl(Part,BLKROGET,&value));return value;}
static void flag(int fd,int value){assert(!ioctl(fd,BLKROSET,&value));}
static void held(void){int fd=open("/dev/vda",O_RDONLY|O_CLOEXEC);assert(fd>=0);assert(flock(fd,LOCK_SH|LOCK_NB)<0&&errno==EWOULDBLOCK);close(fd);}
static unsigned fds(void){DIR*d=opendir("/proc/self/fd");assert(d);unsigned n=0;struct dirent*e;while((e=readdir(d)))if(e->d_name[0]!='.')++n;closedir(d);return n;}
static void pass(const char *s){++Cases;printf("PAD2 WRITE ACCESS CASE %s\n",s);fflush(stdout);}
static void setup(PAD2_LINUX_ESP_CONTEXT*c,int claim,PAD2_LINUX_ESP_LOCK lock,int readonly){
 Fault=SetCalls=Readbacks=ArmCalls=0;Armed=Changed=0;flag(Part,readonly);Pad2LinuxEspInit(c);
 assert(Pad2LinuxEspOpenExpectedProtection(c,"/dev/vda1",Parent,&Expected,lock,claim,readonly));
}
static int arm(const PAD2_LINUX_ESP_CONTEXT*c,void *opaque){
 ++ArmCalls;held();assert(Result.Health.Completed&&Result.Health.VolumeHashesMatch&&ro()==1&&c->PartitionClaim&&c->ExpectedReadOnly==1);
 int mode=*(int*)opaque;
 if(mode==3){((PAD2_LINUX_ESP_CONTEXT*)c)->RecoveryOnly=1;return 1;}
 if(mode!=1)return mode==2?2:0;
 /* Real ordering/flush witness only; not the indexed Python coordinator. */
 int fd=open("/tmp/pad2-access-intent",O_CREAT|O_EXCL|O_WRONLY|O_CLOEXEC,0600);assert(fd>=0);
 const char text[]="access_enable_intent\n";assert(write(fd,text,sizeof(text)-1)==sizeof(text)-1&&!fsync(fd));close(fd);
 Armed=1;return 1;
}
static void restore(PAD2_LINUX_ESP_CONTEXT*c,int failed){
 PAD2_LINUX_ESP_RECOVERY r;PAD2_ESP_PROTECTION_RESULT protected;Pad2LinuxEspRecoveryInit(&r);held();
 PAD2_LINUX_ESP_ERROR original=c->Error;
 assert(failed?Pad2LinuxEspRecoveryOpen(c,ro(),&r):Pad2LinuxEspEndPublication(c,&r));
 if(ro()==0)assert(Pad2LinuxEspProtectClaimed(&r.Context,&protected)&&protected.ReadOnlyObserved==1);
 assert(ro()==1);if(failed)assert(c->Failed&&!memcmp(&original,&c->Error,sizeof(original)));
 Pad2LinuxEspRecoveryClose(&r);Pad2LinuxEspClose(c);if(Armed)assert(!unlink("/tmp/pad2-access-intent"));
}
static void *foreign_mount_thread(void *opaque){
 PAD2_LINUX_ESP_CONTEXT*c=opaque;
 assert(!unshare(CLONE_FS|CLONE_NEWNS)&&!mount(NULL,"/",NULL,MS_REC|MS_PRIVATE,NULL));
 assert(!Pad2LinuxEspRevalidate(c)&&c->Failed&&c->Error.Code==Pad2LinuxEspStateError);
 return NULL;
}
int main(int argc,char**argv){
 assert(argc==3);char model[64]={0},serial[64]={0};int fd=open("/proc/device-tree/model",O_RDONLY);assert(fd>=0&&read(fd,model,63)>0);close(fd);assert(!strcmp(model,"linux,dummy-virt"));
 fd=open("/sys/block/vda/serial",O_RDONLY);assert(fd>=0);ssize_t n=read(fd,serial,63);close(fd);size_t len=strlen("PAD2_IDENTITY_ONLY");assert((n==(ssize_t)len||(n==(ssize_t)len+1&&serial[n-1]=='\n'))&&!memcmp(serial,"PAD2_IDENTITY_ONLY",len));assert(realpath("/sys/class/block/vda",Parent));
 Disk=open("/dev/vda",O_RDONLY|O_CLOEXEC);Part=open("/dev/vda1",O_RDONLY|O_CLOEXEC);assert(Disk>=0&&Part>=0);flag(Disk,0);flag(Part,1);
 PAD2_LINUX_ESP_HEALTH_CONFIG config={"/mount-guard.py",argv[1],"/fsck.fat",argv[2],"/boot"};
 PAD2_LINUX_ESP_CONTEXT c;int yes=1,no=0,wrong=2,mutate=3;unsigned baseline=fds();
 setup(&c,1,Pad2LinuxEspExclusiveOwner,1);int parent=c.ParentFd,part=c.PartitionFd;
 assert(Pad2LinuxEspEnableWriteAccess(&c,&config,arm,&yes,&Result)&&Result.Enabled&&Result.MutationAttempted&&Result.ReadOnlyObserved==0&&ArmCalls==1&&SetCalls==1);
 assert(c.ParentFd==parent&&c.PartitionFd==part&&c.PartitionClaim&&c.ExpectedReadOnly==0&&ro()==0);held();restore(&c,0);assert(fds()==baseline);pass("real health-intent-enable-readback retains owner and restores protection");
 setup(&c,1,Pad2LinuxEspExclusiveOwner,1);assert(Pad2LinuxEspEnableWriteAccess(&c,&config,arm,&yes,&Result));
 assert(!Pad2LinuxEspEnableWriteAccess(&c,&config,arm,&yes,&Result)&&c.Failed&&!Result.MutationAttempted&&SetCalls==1&&ArmCalls==1);restore(&c,1);pass("enabled owner cannot repeat write enablement");
 for(unsigned fault=1;fault<=5;fault++){
  setup(&c,1,Pad2LinuxEspExclusiveOwner,1);Fault=fault;
  assert(!Pad2LinuxEspEnableWriteAccess(&c,&config,arm,&yes,&Result)&&c.Failed&&Result.MutationAttempted&&!Result.Enabled&&ArmCalls==1&&SetCalls==1);
  if(fault==1)assert(ro()==1&&Result.ReadOnlyObserved==1);
  else assert(ro()==0);
  if(fault==2)assert(Result.ReadOnlyObserved==0&&Result.Error.SystemError==EIO);
  if(fault==3)assert(Result.ReadOnlyObserved==-1&&Result.Error.SystemError==EIO);
  if(fault==4)assert(Result.ReadOnlyObserved==1);
  if(fault==5){assert(Result.Error.Code==Pad2LinuxEspBindingError);assert(!unlink("/dev/vda1")&&!rename("/dev/pad2-write-original","/dev/vda1"));}
  Fault=0;restore(&c,1);assert(fds()==baseline);pass(fault==1?"ioctl refusal before effect preserves protection":fault==2?"effective ioctl with failure retains observed RO0 and sticky error":fault==3?"readback failure preserves uncertain effective mutation":fault==4?"readback mismatch refuses transition": "post-change node replacement refuses and recovers original binding");
 }
 for(unsigned k=0;k<3;k++){
  setup(&c,1,Pad2LinuxEspExclusiveOwner,1);int *choice=k==0?&no:k==1?&wrong:&mutate;
  assert(!Pad2LinuxEspEnableWriteAccess(&c,&config,arm,choice,&Result)&&c.Failed&&ArmCalls==1&&!SetCalls&&!Result.MutationAttempted&&ro()==1);
  Pad2LinuxEspClose(&c);assert(fds()==baseline);pass(k==0?"intent refusal blocks all mutation":k==1?"non-one callback result is not acknowledgement":"callback cannot change native owner before enablement");
 }
 setup(&c,1,Pad2LinuxEspExclusiveOwner,1);PAD2_LINUX_ESP_HEALTH_CONFIG bad=config;bad.CheckerSha256="0000000000000000000000000000000000000000000000000000000000000000";
 assert(!Pad2LinuxEspEnableWriteAccess(&c,&bad,arm,&yes,&Result)&&c.Failed&&!ArmCalls&&!SetCalls&&ro()==1);restore(&c,1);pass("failed actual health gate precedes intent and mutation");
 setup(&c,0,Pad2LinuxEspExclusiveOwner,1);assert(!Pad2LinuxEspEnableWriteAccess(&c,&config,arm,&yes,&Result)&&!ArmCalls&&!SetCalls&&ro()==1);Pad2LinuxEspClose(&c);pass("unclaimed owner cannot enable writes");
 setup(&c,1,Pad2LinuxEspSharedObserver,1);assert(!Pad2LinuxEspEnableWriteAccess(&c,&config,arm,&yes,&Result)&&!ArmCalls&&!SetCalls&&ro()==1);Pad2LinuxEspClose(&c);pass("shared observer cannot enable writes");
 setup(&c,1,Pad2LinuxEspExclusiveOwner,1);Pad2LinuxEspSetError(&c,Pad2LinuxEspStateError,"original sticky error",EIO);PAD2_LINUX_ESP_ERROR old=c.Error;
 assert(!Pad2LinuxEspEnableWriteAccess(&c,&config,arm,&yes,&Result)&&!memcmp(&old,&c.Error,sizeof(old))&&!ArmCalls&&!SetCalls);restore(&c,1);pass("failed context never resumes through write access");
 setup(&c,1,Pad2LinuxEspExclusiveOwner,1);assert(!Pad2LinuxEspEnableWriteAccess(&c,&config,NULL,&yes,&Result)&&!ArmCalls&&!SetCalls);restore(&c,1);pass("missing intent callback refuses");
 setup(&c,1,Pad2LinuxEspExclusiveOwner,1);assert(!Pad2LinuxEspEnableWriteAccess(&c,&config,arm,&yes,NULL)&&c.Failed&&!ArmCalls&&!SetCalls);restore(&c,1);pass("missing result refuses without mutation");
 setup(&c,1,Pad2LinuxEspExclusiveOwner,0);assert(!Pad2LinuxEspEnableWriteAccess(&c,&config,arm,&yes,&Result)&&!ArmCalls&&!SetCalls&&ro()==0);restore(&c,1);pass("unexpected unprotected starting state is cleanup only");
 setup(&c,1,Pad2LinuxEspExclusiveOwner,1);PAD2_LINUX_ESP_RECOVERY r;Pad2LinuxEspRecoveryInit(&r);assert(Pad2LinuxEspEndPublication(&c,&r));
 assert(!Pad2LinuxEspEnableWriteAccess(&r.Context,&config,arm,&yes,&Result)&&!ArmCalls&&!SetCalls&&ro()==1);Pad2LinuxEspRecoveryClose(&r);Pad2LinuxEspClose(&c);pass("derived recovery context cannot enable writes");
 setup(&c,1,Pad2LinuxEspExclusiveOwner,1);pid_t child=fork();assert(child>=0);
 if(!child){assert(!Pad2LinuxEspEnableWriteAccess(&c,&config,arm,&yes,&Result)&&c.Failed&&!ArmCalls&&!SetCalls);Pad2LinuxEspClose(&c);_exit(0);}
 int status=0;assert(waitpid(child,&status,0)==child&&status==0&&Pad2LinuxEspRevalidate(&c)&&ro()==1);held();Pad2LinuxEspClose(&c);pass("forked worker cannot reuse original owner or affect parent context");
 setup(&c,1,Pad2LinuxEspExclusiveOwner,1);Pad2LinuxEspSetError(&c,Pad2LinuxEspStateError,"original parent failure",EIO);old=c.Error;child=fork();assert(child>=0);
 if(!child){Pad2LinuxEspRecoveryInit(&r);assert(!Pad2LinuxEspRecoveryOpen(&c,1,&r)&&!r.Context.OwnsResources);Pad2LinuxEspRecoveryClose(&r);Pad2LinuxEspClose(&c);_exit(0);}
 assert(waitpid(child,&status,0)==child&&status==0&&!memcmp(&old,&c.Error,sizeof(old)));restore(&c,1);pass("forked worker cannot derive cleanup authority from failed owner");
 setup(&c,1,Pad2LinuxEspExclusiveOwner,1);int ns=open("/proc/self/ns/mnt",O_RDONLY|O_CLOEXEC);assert(ns>=0);
 assert(!unshare(CLONE_NEWNS)&&!mount(NULL,"/",NULL,MS_REC|MS_PRIVATE,NULL));
 assert(!Pad2LinuxEspRevalidate(&c)&&c.Failed&&c.Error.Code==Pad2LinuxEspStateError);Pad2LinuxEspRecoveryInit(&r);assert(!Pad2LinuxEspRecoveryOpen(&c,1,&r)&&!r.Context.OwnsResources);Pad2LinuxEspRecoveryClose(&r);
 assert(!setns(ns,CLONE_NEWNS));close(ns);restore(&c,1);pass("same process in changed mount namespace cannot use or derive owner");
 setup(&c,1,Pad2LinuxEspExclusiveOwner,1);pthread_t thread;assert(!pthread_create(&thread,NULL,foreign_mount_thread,&c)&&!pthread_join(thread,NULL));
 assert(c.Failed&&ro()==1);restore(&c,1);pass("thread mount namespace is checked rather than process leader namespace");
 for(unsigned failure=1;failure<=2;failure++){
  assert(!TrackedCount);FailAllocation=failure;AllocationCalls=0;Pad2LinuxEspInit(&c);
  assert(!Pad2LinuxEspOpen(&c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspExclusiveOwner,1)&&c.Failed&&c.Error.SystemError==ENOMEM&&!c.OwnsResources&&!c.Before&&!c.After&&TrackedCount==0);
  assert(AllocationCalls==2&&fds()==baseline);FailAllocation=0;Pad2LinuxEspClose(&c);assert(fds()==baseline);
  pass(failure==1?"first context allocation failure releases other allocation and descriptors":"second context allocation failure releases first allocation and descriptors");
 }
 assert(fds()==baseline&&ro()==1&&!TrackedCount);flag(Disk,1);close(Part);close(Disk);assert(Cases==24);
 puts("PAD2_WRITE_ACCESS_RESULT {\"status\":\"PASS\",\"cases\":24,\"scope\":\"VM-only real enrolled health/write-enable/readback/protection restoration and process/thread-namespace ownership with injected errors and tracked allocation failures; callback is a flushed tmpfs intent witness, not the bound index coordinator; no writable mount, payload publication or tablet access\"}");return 0;
}

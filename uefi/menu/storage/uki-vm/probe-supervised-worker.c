/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * VM-only supervision experiment, NOT an updater or installed service.
 * Uses read-only mounts only. The retained context lives in the supervisor;
 * PID/mount namespace init and workers inherit no device/lock descriptors.
 * Single-threaded caller, default SIGCHLD, trusted cooperating root worker.
 */
#define _GNU_SOURCE
#include <assert.h>
#include <sched.h>
#include <signal.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <stddef.h>
#include "../Pad2LinuxEspContext.h"

enum { Plain, ExitError, SignalError, Timeout, DescendantMount, PinnedMount, OwnerDeathMount };
typedef struct { int Gate, Report, ParentPidfd, Scenario; ino_t ParentMount; } CHILD;
typedef struct {
  int Started, Reaped, TimedOut, MainStatusValid, MainStatus;
  int InitStatus, SystemError, NamespaceFd;
} RESULT;
static unsigned Cases;
static char Parent[PATH_MAX];
static PAD2_ESP_IDENTITY Expected={.BlockBytes=4096,.DiskLastBlock=133153,
  .PartitionNumber=1,.FirstBlock=2048,.BlockCount=131072,
  .DiskGuid={0xca,0x12,0xb0,0xc8,0x13,0xb2,0x5d,0x4a,0x96,0xd1,0x5f,0x80,0xd8,0xbb,0xd4,0xea},
  .PartitionGuid={0xa4,0xc0,0xac,0x38,0x83,0xfc,0x7b,0x4c,0xa1,0xa0,0x54,0xab,0xbf,0x68,0x38,0x19}};
static double now(void) { struct timespec t;assert(!clock_gettime(CLOCK_MONOTONIC,&t));return t.tv_sec+t.tv_nsec/1e9; }
static void pass(const char *s) {++Cases;printf("PAD2 SUPERVISED CASE %s\n",s);fflush(stdout);}
static int transfer(int fd,void *buffer,size_t count,int writing) {
  size_t done=0;while(done<count){ssize_t n=writing?write(fd,(char*)buffer+done,count-done):read(fd,(char*)buffer+done,count-done);
    if(n<0&&errno==EINTR)continue;if(n<=0)return 0;done+=(size_t)n;}return 1;
}
static int close_except(int a,int b,int c) {
  int keep[]={a,b,c};for(unsigned i=0;i<3;i++)for(unsigned j=i+1;j<3;j++)if(keep[j]<keep[i]){int n=keep[i];keep[i]=keep[j];keep[j]=n;}
  unsigned first=3;
  for(unsigned i=0;i<3;i++){if(keep[i]<3)return 0;unsigned n=(unsigned)keep[i];if(n>first&&syscall(SYS_close_range,first,n-1,0))return 0;first=n+1;}
  return syscall(SYS_close_range,first,UINT_MAX,0)==0;
}
static int worker(const CHILD *cfg) {
  assert(getpid()==2);struct stat ns;assert(!stat("/proc/self/ns/mnt",&ns)&&ns.st_ino!=cfg->ParentMount);
  int fd=open("/dev/vda",O_RDONLY|O_CLOEXEC);assert(fd>=0);
  assert(flock(fd,LOCK_SH|LOCK_NB)<0&&errno==EWOULDBLOCK);close(fd);
  /* Child inherited no parent/partition claim or BSD lock open descriptions. */
  DIR *d=opendir("/proc/self/fd");assert(d);struct dirent *e;
  while((e=readdir(d))){if(e->d_name[0]=='.')continue;char path[128];snprintf(path,sizeof(path),"/proc/self/fd/%s",e->d_name);struct stat st;
    assert(!stat(path,&st));assert(!S_ISBLK(st.st_mode));}closedir(d);
  if(cfg->Scenario==ExitError)return 4;
  if(cfg->Scenario==SignalError){assert(kill(getpid(),SIGKILL)==0);_exit(99);}
  if(cfg->Scenario==Timeout)for(;;)pause();
  if(cfg->Scenario==DescendantMount||cfg->Scenario==PinnedMount||cfg->Scenario==OwnerDeathMount){
    assert(!mount("/dev/vda1","/boot","vfat",MS_RDONLY|MS_NOSUID|MS_NODEV|MS_NOEXEC,NULL));
    struct stat st;assert(!stat("/dev/vda1",&st));dev_t dev=st.st_rdev;assert(!stat("/boot",&st)&&st.st_dev==dev);
    int held=open("/boot",O_RDONLY|O_DIRECTORY|O_CLOEXEC);assert(held>=0);
    if(cfg->Scenario==OwnerDeathMount){
      int ready=open("/run/supervised-owner-mounted",O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);assert(ready>=0);
      assert(write(ready,"mounted\n",8)==8);close(ready);for(;;)pause();
    }
    if(cfg->Scenario==DescendantMount){int ready[2];assert(!pipe2(ready,O_CLOEXEC));pid_t child=fork();assert(child>=0);
      if(!child){close(ready[0]);char byte=1;assert(transfer(ready[1],&byte,1,1));close(ready[1]);for(;;)pause();}
      close(ready[1]);char byte;assert(transfer(ready[0],&byte,1,0)&&byte==1);close(ready[0]);}
    close(held); /* Descendant retains its own copy; namespace init must end it. */
  }
  return 0;
}
static int namespace_init(void *opaque) {
  CHILD cfg=*(CHILD*)opaque;
  if(!close_except(cfg.Gate,cfg.Report,cfg.ParentPidfd))_exit(120);
  if(prctl(PR_SET_PDEATHSIG,SIGKILL)||mount(NULL,"/",NULL,MS_REC|MS_PRIVATE,NULL))_exit(121);
  struct pollfd parent={.fd=cfg.ParentPidfd,.events=POLLIN};
  if(poll(&parent,1,0)!=0)_exit(122); /* Covers death before prctl was armed. */
  int ready=1;if(!transfer(cfg.Report,&ready,sizeof(ready),1))_exit(123);
  char permit=0;if(!transfer(cfg.Gate,&permit,1,0)||permit!=1)_exit(124);
  close(cfg.Gate);
  /* Never exec namespace PID 1: it retains the parent-death contract. */
  pid_t main=fork();if(main<0)_exit(125);
  if(!main){close(cfg.Report);close(cfg.ParentPidfd);_exit(worker(&cfg));}
  int status=0;pid_t got;do got=waitpid(main,&status,0);while(got<0&&errno==EINTR);
  if(got!=main)_exit(126);
  if(!transfer(cfg.Report,&status,sizeof(status),1))_exit(127);
  /* Exiting PID 1 makes the kernel kill/reap remaining namespace processes. */
  _exit(0);
}
static int reap(pid_t child,int *status) {pid_t got;do got=waitpid(child,status,0);while(got<0&&errno==EINTR);return got==child;}
static int supervise(PAD2_LINUX_ESP_CONTEXT *c,int scenario,int retain_namespace,double seconds,RESULT *r) {
  memset(r,0,sizeof(*r));r->NamespaceFd=-1;
  if(!c->Ready||c->Failed||c->Lock!=Pad2LinuxEspExclusiveOwner||c->PartitionClaim||!Pad2LinuxEspRevalidate(c))return 0;
  struct sigaction sa;if(sigaction(SIGCHLD,NULL,&sa)||sa.sa_handler!=SIG_DFL||(sa.sa_flags&SA_NOCLDWAIT))return 0;
  int self=(int)syscall(SYS_pidfd_open,getpid(),0);if(self<0){r->SystemError=errno;return 0;}
  int gate[2],report[2];assert(!socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,gate));assert(!pipe2(report,O_CLOEXEC));
  struct stat ns;assert(!stat("/proc/self/ns/mnt",&ns));
  CHILD cfg={.Gate=gate[1],.Report=report[1],.ParentPidfd=self,.Scenario=scenario,.ParentMount=ns.st_ino};
  size_t size=1024*1024;void *stack=mmap(NULL,size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_STACK,-1,0);assert(stack!=MAP_FAILED);
  pid_t child=clone(namespace_init,(char*)stack+size,CLONE_NEWPID|CLONE_NEWNS|SIGCHLD,&cfg);
  close(gate[1]);close(report[1]);close(self);
  if(child<0){r->SystemError=errno;close(gate[0]);close(report[0]);munmap(stack,size);return 0;}
  int pidfd=(int)syscall(SYS_pidfd_open,child,0),status=0;
  if(pidfd<0){r->SystemError=errno;close(gate[0]);r->Reaped=reap(child,&status);close(report[0]);munmap(stack,size);return 0;}
  struct pollfd output={.fd=report[0],.events=POLLIN};int ready=0;
  int polled;do polled=poll(&output,1,5000);while(polled<0&&errno==EINTR);
  if(polled<=0||!transfer(report[0],&ready,sizeof(ready),0)||ready!=1)goto cancel;
  char path[80];snprintf(path,sizeof(path),"/proc/%ld/ns/mnt",(long)child);
  r->NamespaceFd=open(path,O_RDONLY|O_CLOEXEC);if(r->NamespaceFd<0)goto cancel;
  struct stat owned;if(fstat(r->NamespaceFd,&owned)||owned.st_ino==ns.st_ino)goto cancel;
  char permit=1;if(send(gate[0],&permit,1,MSG_NOSIGNAL)!=1)goto cancel;
  close(gate[0]);gate[0]=-1;r->Started=1;
  double deadline=now()+seconds;
  for(;;){pid_t got=waitpid(child,&status,WNOHANG);if(got==child){r->Reaped=1;break;}
    if(got<0&&errno!=EINTR)goto cancel;
    if(now()>deadline){r->TimedOut=1;goto cancel;}usleep(10000);}
  r->InitStatus=status;
  if(WIFEXITED(status)&&WEXITSTATUS(status)==0&&transfer(report[0],&r->MainStatus,sizeof(r->MainStatus),0))r->MainStatusValid=1;
  goto done;
cancel:
  (void)syscall(SYS_pidfd_send_signal,pidfd,SIGKILL,NULL,0);
  r->Reaped=reap(child,&status);r->InitStatus=status;
done:
  if(gate[0]>=0)close(gate[0]);close(pidfd);close(report[0]);munmap(stack,size);
  if(r->NamespaceFd>=0&&!retain_namespace){close(r->NamespaceFd);r->NamespaceFd=-1;}
  /* Success here means observed process completion only, never restoration. */
  return r->Started&&r->Reaped&&r->MainStatusValid&&!r->TimedOut;
}
static void held(PAD2_LINUX_ESP_CONTEXT *c){int fd=open("/dev/vda",O_RDONLY|O_CLOEXEC);assert(fd>=0);assert(flock(fd,LOCK_SH|LOCK_NB)<0&&errno==EWOULDBLOCK);close(fd);assert(Pad2LinuxEspRevalidate(c));}
static void deny_child_pidfd(void){
  struct sock_filter code[]={BPF_STMT(BPF_LD|BPF_W|BPF_ABS,offsetof(struct seccomp_data,nr)),
    BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,SYS_pidfd_open,0,3),
    BPF_STMT(BPF_LD|BPF_W|BPF_ABS,offsetof(struct seccomp_data,args[0])),
    BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,(unsigned)getpid(),1,0),
    BPF_STMT(BPF_RET|BPF_K,SECCOMP_RET_ERRNO|ENOSYS),BPF_STMT(BPF_RET|BPF_K,SECCOMP_RET_ALLOW)};
  struct sock_fprog program={.len=sizeof(code)/sizeof(code[0]),.filter=code};assert(!prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0));assert(!prctl(PR_SET_SECCOMP,SECCOMP_MODE_FILTER,&program));
}
static void owner_death(void){
  assert(unlink("/run/supervised-owner-mounted")==0||errno==ENOENT);
  pid_t owner=fork();assert(owner>=0);
  if(!owner){PAD2_LINUX_ESP_CONTEXT c;RESULT r;Pad2LinuxEspInit(&c);
    assert(Pad2LinuxEspOpen(&c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspExclusiveOwner,0));
    (void)supervise(&c,OwnerDeathMount,0,30,&r);_exit(111);}
  /* This is our unreaped child, so its numeric ID cannot be recycled here. */
  int pidfd=(int)syscall(SYS_pidfd_open,owner,0);assert(pidfd>=0);
  double deadline=now()+10;int status;
  while(access("/run/supervised-owner-mounted",F_OK)){
    assert(waitpid(owner,&status,WNOHANG)==0&&now()<deadline);usleep(10000);}
  int claim=open("/dev/vda1",O_RDONLY|O_CLOEXEC|O_EXCL);assert(claim<0&&errno==EBUSY);
  int parent=open("/dev/vda",O_RDONLY|O_CLOEXEC);assert(parent>=0);
  assert(flock(parent,LOCK_SH|LOCK_NB)<0&&errno==EWOULDBLOCK);
  assert(syscall(SYS_pidfd_send_signal,pidfd,SIGKILL,NULL,0)==0);close(pidfd);
  assert(reap(owner,&status)&&WIFSIGNALED(status)&&WTERMSIG(status)==SIGKILL);
  deadline=now()+5;
  for(;;){claim=open("/dev/vda1",O_RDONLY|O_CLOEXEC|O_EXCL);if(claim>=0){close(claim);break;}
    assert(errno==EBUSY&&now()<deadline);usleep(10000);}
  assert(!flock(parent,LOCK_SH|LOCK_NB));close(parent);
  pass("owner-SIGKILL-ends-namespace-tree-and-releases-readonly-mount");
}
int main(void){
  char model[64]={0},serial[64]={0};int fd=open("/proc/device-tree/model",O_RDONLY);assert(fd>=0&&read(fd,model,63)>0);close(fd);assert(!strcmp(model,"linux,dummy-virt"));
  fd=open("/sys/block/vda/serial",O_RDONLY);assert(fd>=0);ssize_t n=read(fd,serial,63);close(fd);size_t len=strlen("PAD2_IDENTITY_ONLY");assert((n==(ssize_t)len||(n==(ssize_t)len+1&&serial[n-1]=='\n'))&&!memcmp(serial,"PAD2_IDENTITY_ONLY",len));assert(realpath("/sys/class/block/vda",Parent));
  PAD2_LINUX_ESP_CONTEXT c;RESULT r;
  for(int scenario=Plain;scenario<=PinnedMount;scenario++){
    Pad2LinuxEspInit(&c);assert(Pad2LinuxEspOpen(&c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspExclusiveOwner,0));int owner=c.ParentFd;
    int ok=supervise(&c,scenario,scenario==PinnedMount,scenario==Timeout?0.2:10,&r);
    assert(c.ParentFd==owner);held(&c);
    if(scenario==Timeout)assert(!ok&&r.TimedOut&&r.Reaped&&WIFSIGNALED(r.InitStatus)&&WTERMSIG(r.InitStatus)==SIGKILL);
    else {assert(ok&&r.Reaped&&r.MainStatusValid);if(scenario==SignalError)assert(WIFSIGNALED(r.MainStatus)&&WTERMSIG(r.MainStatus)==SIGKILL);
      else assert(WIFEXITED(r.MainStatus)&&WEXITSTATUS(r.MainStatus)==(scenario==ExitError?4:0));}
    if(scenario==PinnedMount){
      int claim=open("/dev/vda1",O_RDONLY|O_CLOEXEC|O_EXCL);assert(claim<0&&errno==EBUSY);assert(r.NamespaceFd>=0);close(r.NamespaceFd);r.NamespaceFd=-1;
    }
    double deadline=now()+5;for(;;){int claim=open("/dev/vda1",O_RDONLY|O_CLOEXEC|O_EXCL);if(claim>=0){close(claim);break;}assert(errno==EBUSY&&now()<deadline);usleep(10000);}
    assert(Pad2LinuxEspSetPartitionClaim(&c,1));held(&c);Pad2LinuxEspClose(&c);
    pass((const char*[]){"normal-worker-return-retains-owner","nonzero-worker-return-retains-owner","worker-signal-retains-owner","timeout-kills-owned-namespace-init","init-exit-ends-descendant-and-hidden-readonly-mount","retained-namespace-handle-defers-claim-until-released"}[scenario]);
  }
  owner_death();
  Pad2LinuxEspInit(&c);assert(Pad2LinuxEspOpen(&c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspSharedObserver,0));assert(!supervise(&c,Plain,0,1,&r)&&!r.Started);Pad2LinuxEspClose(&c);pass("shared-observer-cannot-supervise-publication-worker");
  Pad2LinuxEspInit(&c);assert(Pad2LinuxEspOpen(&c,"/dev/vda1",Parent,&Expected,Pad2LinuxEspExclusiveOwner,0));
  struct sigaction ignored={.sa_handler=SIG_IGN},old;assert(!sigaction(SIGCHLD,&ignored,&old));assert(!supervise(&c,Plain,0,1,&r)&&!r.Started);assert(!sigaction(SIGCHLD,&old,NULL));held(&c);pass("ignored-SIGCHLD-refused-before-spawn");
  deny_child_pidfd();assert(!supervise(&c,Plain,0,1,&r)&&!r.Started&&r.Reaped&&r.SystemError==ENOSYS);held(&c);Pad2LinuxEspClose(&c);pass("missing-child-pidfd-cancels-before-worker-release");
  assert(Cases==10);
  puts("PAD2_SUPERVISED_WORKER_RESULT {\"status\":\"PASS\",\"cases\":10,\"scope\":\"VM-only private mount/PID namespace supervision with retained native owner; read-only mounts including owner death, no publication or write enable; no installed service or hard wait bound\"}");return 0;
}

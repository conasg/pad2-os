/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Owned Linux PID/mount namespace supervisor with bounded opaque relay.
 * Caller is serialized, trusted root with default SIGCHLD. Namespace init
 * never execs; worker inherits only its checkpoint socket and init lifeline.
 * Create returns paused: construct the outer endpoint before Resume.
 */
#ifndef PAD2_LINUX_NAMESPACE_SUPERVISOR_H
#define PAD2_LINUX_NAMESPACE_SUPERVISOR_H
#include <dirent.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <sys/statvfs.h>
#include <sys/vfs.h>
#include "Pad2NamespaceRelay.h"
typedef struct {int Source,Target;dev_t Device;char Path[512];} PAD2_SUPERVISOR_MOUNT;
typedef struct {int Interpreter,Script;char Library[512];} PAD2_SUPERVISOR_PROFILE;
typedef struct {int Okay,Error;dev_t Device;ino_t Inode;} PAD2_SUPERVISOR_READY;
typedef struct {PAD2_NAMESPACE_RELAY_RESULT Relay;int WorkerValid,WorkerStatus;} REPORT;
typedef struct {
  pid_t Owner,Child;int Pidfd,NamespaceFd,ReportFd,GateFd,ReadyFd,MountFd,MountPhase,Reaped,Status,ReportValid;dev_t MountDevice;char MountPath[512];
  REPORT Report;void *Stack;size_t StackBytes;
} SUPERVISOR;
typedef struct {int Socket,Gate,Report,Parent,Ready;PAD2_SUPERVISOR_MOUNT Mount;PAD2_SUPERVISOR_PROFILE Profile;char Mode[64],Root[512],Session[65];unsigned Timeout;} CHILD;

static int close_except(const int *values,size_t count){
  int keep[16];if(count>16)return 0;
  for(size_t i=0;i<count;i++){if(values[i]<3)return 0;keep[i]=values[i];}
  for(size_t i=0;i<count;i++)for(size_t j=i+1;j<count;j++){if(keep[j]<keep[i]){int n=keep[i];keep[i]=keep[j];keep[j]=n;}if(keep[j]==keep[i])return 0;}
  unsigned first=3;
  for(size_t i=0;i<count;i++){unsigned n=(unsigned)keep[i];if(n>first&&syscall(SYS_close_range,first,n-1,0))return 0;first=n+1;}
  return !syscall(SYS_close_range,first,UINT_MAX,0);
}
static int reap(pid_t child,int *status){pid_t got;do got=waitpid(child,status,0);while(got<0&&errno==EINTR);return got==child;}
static int alive(int pidfd){struct pollfd p={.fd=pidfd,.events=POLLIN};return poll(&p,1,0)==0;}
static int namespace_init(void *opaque){
  CHILD c=*(CHILD*)opaque;int keep[10]={c.Socket,c.Gate,c.Report,c.Parent};size_t kept=4;
  if(c.Mount.Source>=0){keep[kept++]=c.Mount.Source;keep[kept++]=c.Mount.Target;keep[kept++]=c.Ready;}
  if(c.Profile.Interpreter>=0){keep[kept++]=c.Profile.Interpreter;keep[kept++]=c.Profile.Script;}
  if(!close_except(keep,kept)||getpid()!=1||prctl(PR_SET_PDEATHSIG,SIGKILL)||!alive(c.Parent))_exit(120);
  char gate=0;if(recv(c.Gate,&gate,1,0)!=1||gate!=1)_exit(121);
  if(mount(NULL,"/",NULL,MS_REC|MS_PRIVATE,NULL)||umount2("/proc",MNT_DETACH)||
     mount("proc","/proc","proc",MS_NOSUID|MS_NODEV|MS_NOEXEC,NULL))_exit(122);
  int mountroot=-1;
  if(c.Mount.Source>=0){
    PAD2_SUPERVISOR_READY ready={0};char source[64],target[64];
    /* Inherited O_PATH fds retain their original vfsmount. Mounting onto one
     * after CLONE_NEWNS targets the outer namespace and is correctly refused
     * with EINVAL. Reopen in this namespace, retaining exact inode identity. */
    struct stat approved,current;int localtarget=open(c.Mount.Path,O_PATH|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(localtarget<0||fstat(c.Mount.Target,&approved)||fstat(localtarget,&current)||
       approved.st_dev!=current.st_dev||approved.st_ino!=current.st_ino){
      if(localtarget>=0)close(localtarget);ready.Error=ESTALE;
      (void)write(c.Ready,&ready,sizeof(ready));_exit(134);
    }
    close(c.Mount.Target);c.Mount.Target=localtarget;
    snprintf(source,sizeof(source),"/proc/self/fd/%d",c.Mount.Source);snprintf(target,sizeof(target),"/proc/self/fd/%d",c.Mount.Target);
    if(mount(source,target,"vfat",MS_NOSUID|MS_NODEV|MS_NOEXEC,"flush"))ready.Error=errno;
    else {
      mountroot=open(c.Mount.Path,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);struct stat st;struct statvfs flags;struct statfs fs;
      if(mountroot>=0&&!fstat(mountroot,&st)&&st.st_dev==c.Mount.Device&&!fstatvfs(mountroot,&flags)&&!(flags.f_flag&ST_RDONLY)&&
         (flags.f_flag&(ST_NOSUID|ST_NODEV|ST_NOEXEC))==(ST_NOSUID|ST_NODEV|ST_NOEXEC)&&!fstatfs(mountroot,&fs)&&fs.f_type==0x4d44){ready.Okay=1;ready.Device=st.st_dev;ready.Inode=st.st_ino;}
      else ready.Error=EIO;
    }
    close(c.Mount.Source);close(c.Mount.Target);c.Mount.Source=c.Mount.Target=-1;
    if(write(c.Ready,&ready,sizeof(ready))!=sizeof(ready))_exit(133);close(c.Ready);
    if(!ready.Okay){dprintf(STDERR_FILENO,"PAD2 supervised mount refused: errno %d\n",ready.Error);_exit(134);}
    if(recv(c.Gate,&gate,1,0)!=1||gate!=2)_exit(135);
  }
  close(c.Gate);
  int local[2];if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,local))_exit(123);
  int one=1;if(setsockopt(local[0],SOL_SOCKET,SO_PASSCRED,&one,sizeof(one))||setsockopt(local[1],SOL_SOCKET,SO_PASSCRED,&one,sizeof(one)))_exit(124);
  PAD2_RELAY_SOCKET outer,inner;
  if(!Pad2RelayPinSocket(c.Socket,&outer)||!Pad2RelayPinSocket(local[0],&inner))_exit(131);
  int worker_gate[2];if(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,worker_gate))_exit(132);
  int self=(int)syscall(SYS_pidfd_open,getpid(),0);if(self<0)_exit(125);
  pid_t worker=fork();if(worker<0)_exit(126);
  if(!worker){
    int child_keep[6]={local[1],self,worker_gate[1]};size_t child_count=3;
    if(mountroot>=0)child_keep[child_count++]=mountroot;
    if(c.Profile.Interpreter>=0){child_keep[child_count++]=c.Profile.Interpreter;child_keep[child_count++]=c.Profile.Script;}
    if(!close_except(child_keep,child_count))_exit(127);
    if(recv(worker_gate[1],&gate,1,0)!=1||gate!=1)_exit(128);close(worker_gate[1]);
    if(fcntl(local[1],F_SETFD,0)||fcntl(self,F_SETFD,0))_exit(129);
    char socket_arg[32],parent_arg[32],mount_arg[32],script_arg[64],library[560];
    snprintf(socket_arg,sizeof(socket_arg),"%d",local[1]);snprintf(parent_arg,sizeof(parent_arg),"%d",self);snprintf(mount_arg,sizeof(mount_arg),"%d",mountroot);
    char *script="/app/namespace-relay-worker.py";
    if(c.Profile.Interpreter>=0){
      if(fcntl(c.Profile.Interpreter,F_SETFD,0)||fcntl(c.Profile.Script,F_SETFD,0))_exit(136);
      snprintf(script_arg,sizeof(script_arg),"/proc/self/fd/%d",c.Profile.Script);script=script_arg;
    }
    if(mountroot>=0&&fcntl(mountroot,F_SETFD,0))_exit(137);
    snprintf(library,sizeof(library),"PAD2_HELPERS=%s",c.Profile.Interpreter>=0?c.Profile.Library:"/app");
    char *args[]={"python3","-I",script,c.Mode,c.Root,c.Session,socket_arg,parent_arg,mount_arg,NULL};
    char *env[]={"PATH=/bin:/usr/bin:/usr/sbin","PYTHONUNBUFFERED=1",library,NULL};
    if(c.Profile.Interpreter>=0)fexecve(c.Profile.Interpreter,args,env);
    else execve("/usr/bin/python3.13",args,env);
    _exit(130);
  }
  if(mountroot>=0)close(mountroot);if(c.Profile.Interpreter>=0){close(c.Profile.Interpreter);close(c.Profile.Script);}
  close(worker_gate[1]);close(local[1]);close(self);int owned=(int)syscall(SYS_pidfd_open,worker,0);REPORT report={0};
  if(owned<0){close(worker_gate[0]);close(local[0]);report.Relay.Reason=Pad2RelayInputError;report.WorkerValid=reap(worker,&report.WorkerStatus);}
  else {
    gate=1;
    if(send(worker_gate[0],&gate,1,MSG_NOSIGNAL)!=1){report.Relay.Reason=Pad2RelayIoError;}
    else {close(worker_gate[0]);worker_gate[0]=-1;(void)Pad2NamespaceRelay(&outer,c.Parent,&inner,owned,worker,c.Timeout,&report.Relay);}
    if(worker_gate[0]>=0)close(worker_gate[0]);
    /* Idle close is not process completion. Allow normal exit briefly, then
     * terminate only the current owned worker; PID1 exit ends descendants. */
    close(local[0]);local[0]=-1; /* Revoke forwarding before any grace period. */
    struct pollfd p={.fd=owned,.events=POLLIN};int wait=1000;
    int ended;do ended=poll(&p,1,wait);while(ended<0&&errno==EINTR);
    if(ended<=0)(void)syscall(SYS_pidfd_send_signal,owned,SIGKILL,NULL,0);
    report.WorkerValid=reap(worker,&report.WorkerStatus);close(owned);
  }
  (void)write(c.Report,&report,sizeof(report));close(c.Report);close(c.Socket);close(c.Parent);_exit(0);
}

/* Actual direct child/pidfd construction, not adoption of a reported PID. */
static void *Pad2SupervisorCreateEx(int socket,const char *mode,const char *root,const char *session,unsigned timeout,const PAD2_SUPERVISOR_MOUNT *grant,const PAD2_SUPERVISOR_PROFILE *profile){
  if(geteuid()!=0||getegid()!=0||!mode||!root||!session||strlen(mode)>=64||strlen(root)>=512||strlen(session)!=64||!timeout||timeout>60000||!Pad2RelaySocket(socket))return NULL;
  struct sigaction disposition;if(sigaction(SIGCHLD,NULL,&disposition)||disposition.sa_handler!=SIG_DFL||(disposition.sa_flags&SA_NOCLDWAIT))return NULL;
  DIR *tasks=opendir("/proc/self/task");if(!tasks)return NULL;unsigned threads=0;struct dirent *entry;
  while((entry=readdir(tasks)))if(entry->d_name[0]!='.')++threads;closedir(tasks);if(threads!=1)return NULL;
  int mounted=grant!=NULL;struct stat source_stat,target_stat;
  if(mounted&&(!grant->Path[0]||grant->Path[0]!='/'||strnlen(grant->Path,sizeof(grant->Path))==sizeof(grant->Path)||
     fstat(grant->Source,&source_stat)||!S_ISBLK(source_stat.st_mode)||source_stat.st_rdev!=grant->Device||fstat(grant->Target,&target_stat)||!S_ISDIR(target_stat.st_mode)||target_stat.st_uid!=0||(target_stat.st_mode&0022)))return NULL;
  int ready_pipe[2]={-1,-1};if(mounted&&pipe2(ready_pipe,O_CLOEXEC))return NULL;
  int gate[2],report[2];if(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,gate)){if(mounted){close(ready_pipe[0]);close(ready_pipe[1]);}return NULL;}
  if(pipe2(report,O_CLOEXEC)){close(gate[0]);close(gate[1]);if(mounted){close(ready_pipe[0]);close(ready_pipe[1]);}return NULL;}
  int parent=(int)syscall(SYS_pidfd_open,getpid(),0),child_socket=fcntl(socket,F_DUPFD_CLOEXEC,3);
  int mountsource=-1,mounttarget=-1,interpreter=-1,script=-1;
  SUPERVISOR *s=calloc(1,sizeof(*s));if(s)s->Pidfd=s->NamespaceFd=s->GateFd=s->ReadyFd=s->MountFd=-1;
  if(!s||parent<0||child_socket<0)goto fail;
  s->Owner=getpid();s->Pidfd=s->NamespaceFd=s->GateFd=s->ReadyFd=s->MountFd=-1;s->ReportFd=report[0];s->ReadyFd=ready_pipe[0];s->StackBytes=1024*1024;
  s->Stack=mmap(NULL,s->StackBytes,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_STACK,-1,0);
  if(s->Stack==MAP_FAILED){s->Stack=NULL;goto fail;}
  if(mounted){mountsource=fcntl(grant->Source,F_DUPFD_CLOEXEC,3);mounttarget=fcntl(grant->Target,F_DUPFD_CLOEXEC,3);if(mountsource<0||mounttarget<0)goto fail;}
  if(profile){interpreter=fcntl(profile->Interpreter,F_DUPFD_CLOEXEC,3);script=fcntl(profile->Script,F_DUPFD_CLOEXEC,3);if(interpreter<0||script<0||strnlen(profile->Library,sizeof(profile->Library))==sizeof(profile->Library))goto fail;}
  CHILD c={.Socket=child_socket,.Gate=gate[1],.Report=report[1],.Parent=parent,.Timeout=timeout,.Ready=ready_pipe[1],.Mount={.Source=mountsource,.Target=mounttarget},.Profile={.Interpreter=interpreter,.Script=script}};
  if(mounted){c.Mount.Device=grant->Device;strcpy(c.Mount.Path,grant->Path);s->MountDevice=grant->Device;strcpy(s->MountPath,grant->Path);}
  if(profile)strcpy(c.Profile.Library,profile->Library);
  strcpy(c.Mode,mode);strcpy(c.Root,root);strcpy(c.Session,session);
  s->Child=clone(namespace_init,(char*)s->Stack+s->StackBytes,CLONE_NEWPID|CLONE_NEWNS|SIGCHLD,&c);
  if(s->Child<0)goto fail;
  if(mounted){close(mountsource);mountsource=-1;close(mounttarget);mounttarget=-1;close(ready_pipe[1]);ready_pipe[1]=-1;}
  if(profile){close(interpreter);interpreter=-1;close(script);script=-1;}
  close(gate[1]);gate[1]=-1;close(report[1]);report[1]=-1;close(parent);parent=-1;close(child_socket);child_socket=-1;
  s->Pidfd=(int)syscall(SYS_pidfd_open,s->Child,0);
  char path[80];snprintf(path,sizeof(path),"/proc/%ld/ns/mnt",(long)s->Child);s->NamespaceFd=open(path,O_RDONLY|O_CLOEXEC);
  if(s->Pidfd<0||s->NamespaceFd<0){close(gate[0]);gate[0]=-1;(void)reap(s->Child,&s->Status);goto fail;}
  s->GateFd=gate[0];return s;

fail:
  for(unsigned i=0;i<2;i++){if(gate[i]>=0)close(gate[i]);if(report[i]>=0)close(report[i]);}
  if(parent>=0)close(parent);if(child_socket>=0)close(child_socket);
  for(unsigned i=0;i<2;i++)if(ready_pipe[i]>=0)close(ready_pipe[i]);
  if(mountsource>=0)close(mountsource);if(mounttarget>=0)close(mounttarget);if(interpreter>=0)close(interpreter);if(script>=0)close(script);
  if(s){if(s->Pidfd>=0)close(s->Pidfd);if(s->NamespaceFd>=0)close(s->NamespaceFd);if(s->Stack)munmap(s->Stack,s->StackBytes);free(s);}return NULL;
}
static int Pad2SupervisorHandle(void *opaque){SUPERVISOR*s=opaque;return s&&s->Owner==getpid()&&!s->Reaped?s->Pidfd:-1;}
static int Pad2SupervisorFinish(void *opaque,int terminate,int *out){
  SUPERVISOR*s=opaque;if(!s||s->Owner!=getpid()||s->Reaped||!out)return 0;
  if(terminate&&(syscall(SYS_pidfd_send_signal,s->Pidfd,SIGKILL,NULL,0)&&errno!=ESRCH))return 0;
  struct pollfd p={.fd=s->Pidfd,.events=POLLIN};int ready;do ready=poll(&p,1,5000);while(ready<0&&errno==EINTR);if(ready<=0)return 0;
  if(!reap(s->Child,&s->Status))return 0;s->Reaped=1;
  size_t done=0;while(done<sizeof(s->Report)){ssize_t n=read(s->ReportFd,(char*)&s->Report+done,sizeof(s->Report)-done);if(n<0&&errno==EINTR)continue;if(n<=0)break;done+=(size_t)n;}
  s->ReportValid=done==sizeof(s->Report);out[0]=s->Status;out[1]=s->ReportValid;out[2]=s->Report.WorkerValid;out[3]=s->Report.WorkerStatus;
  out[4]=s->Report.Relay.Reason;out[5]=s->Report.Relay.Phase;out[6]=(int)s->Report.Relay.Requests;out[7]=(int)s->Report.Relay.Acknowledgements;out[8]=s->Report.Relay.SystemError;
  if(s->GateFd>=0)close(s->GateFd);if(s->ReadyFd>=0)close(s->ReadyFd);if(s->MountFd>=0)close(s->MountFd);close(s->Pidfd);close(s->NamespaceFd);close(s->ReportFd);munmap(s->Stack,s->StackBytes);free(s);return 1;
}

static int Pad2SupervisorResume(void *opaque){
  SUPERVISOR*s=opaque;if(!s||s->Owner!=getpid()||s->Reaped||s->GateFd<0)return 0;
  char permit=s->ReadyFd>=0&&s->MountPhase==2?2:1;
  if(s->MountDevice&&s->MountPhase!=0&&s->MountPhase!=2)return 0;
  if(send(s->GateFd,&permit,1,MSG_NOSIGNAL)!=1)return 0;
  if(s->MountDevice&&s->MountPhase==0){s->MountPhase=1;return 1;}
  close(s->GateFd);s->GateFd=-1;s->MountPhase=3;return 1;
}
static int Pad2SupervisorObserveMount(void *opaque){
  SUPERVISOR*s=opaque;if(!s||s->Owner!=getpid()||s->Reaped||s->MountPhase!=1||s->ReadyFd<0)return 0;
  struct pollfd p[2]={{.fd=s->Pidfd,.events=POLLIN},{.fd=s->ReadyFd,.events=POLLIN}};int rc;do rc=poll(p,2,5000);while(rc<0&&errno==EINTR);
  if(rc<=0||!(p[1].revents&POLLIN)){errno=rc==0?ETIMEDOUT:ECHILD;return 0;}
  PAD2_SUPERVISOR_READY ready;if(read(s->ReadyFd,&ready,sizeof(ready))!=sizeof(ready)){errno=EIO;return 0;}
  if(!ready.Okay||ready.Device!=s->MountDevice){errno=ready.Error?ready.Error:EIO;return 0;}
  char path[PATH_MAX];if(snprintf(path,sizeof(path),"/proc/%ld/root%s",(long)s->Child,s->MountPath)>=(int)sizeof(path))return 0;
  int fd=open(path,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);struct stat st;struct statvfs flags;struct statfs fs;
  if(fd<0)return 0;
  if(fstat(fd,&st)||st.st_dev!=s->MountDevice||st.st_ino!=ready.Inode||fstatvfs(fd,&flags)||(flags.f_flag&ST_RDONLY)||
     (flags.f_flag&(ST_NOSUID|ST_NODEV|ST_NOEXEC))!=(ST_NOSUID|ST_NODEV|ST_NOEXEC)||fstatfs(fd,&fs)||fs.f_type!=0x4d44){close(fd);return 0;}
  s->MountFd=fd;s->MountPhase=2;return 1;
}
static void *Pad2SupervisorCreate(int socket,const char *mode,const char *root,const char *session,unsigned timeout){return Pad2SupervisorCreateEx(socket,mode,root,session,timeout,NULL,NULL);}
#endif

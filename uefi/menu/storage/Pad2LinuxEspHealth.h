/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Returned-error, held-context Linux health observation. No mount/repair,
 * protection changes or update authorization. Requires an exclusive partition
 * claim; parent ownership stays alive in the calling process throughout.
 */
#ifndef PAD2_LINUX_ESP_HEALTH_H
#define PAD2_LINUX_ESP_HEALTH_H
#include "Pad2LinuxEspContext.h"
#include <openssl/evp.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>

typedef enum {
  Pad2HealthInput, Pad2HealthPinHelpers, Pad2HealthMountBefore,
  Pad2HealthFatProfile, Pad2HealthHashBefore, Pad2HealthChecker,
  Pad2HealthHashAfter, Pad2HealthMountAfter, Pad2HealthRevalidate,
  Pad2HealthComplete
} PAD2_LINUX_ESP_HEALTH_PHASE;
typedef struct {
  const char *Guard, *GuardSha256, *Checker, *CheckerSha256, *MountTarget;
} PAD2_LINUX_ESP_HEALTH_CONFIG;
typedef struct {
  PAD2_LINUX_ESP_HEALTH_PHASE Phase;
  int ChildExitValid, ChildExit, ChildSignal, TimedOut;
  int VolumeHashesMatch, Completed;
} PAD2_LINUX_ESP_HEALTH_RESULT;
static void Pad2HealthSetError(PAD2_LINUX_ESP_CONTEXT *c, const char *message, int error) {
  Pad2LinuxEspSetError(c,Pad2LinuxEspHealthError,message,error);
}
static int Pad2HealthHash(PAD2_LINUX_ESP_CONTEXT *c, int fd, uint64_t bytes, uint8_t out[32]) {
  EVP_MD_CTX *hash=EVP_MD_CTX_new();
  if (!hash || EVP_DigestInit_ex(hash,EVP_sha256(),NULL)!=1) {
    EVP_MD_CTX_free(hash); { Pad2HealthSetError(c,"SHA256 unavailable",0); return 0; }
  }
  uint8_t buffer[65536]; uint64_t done=0; unsigned length=0;
  while(done<bytes) {
    size_t n=bytes-done>sizeof(buffer)?sizeof(buffer):(size_t)(bytes-done);
    ssize_t got=pread(fd,buffer,n,(off_t)done);
    if(got<0 && errno==EINTR)continue;
    if(got<=0) { int saved=got<0?errno:0; EVP_MD_CTX_free(hash); { Pad2HealthSetError(c,"short health/hash read",saved); return 0; } }
    if(EVP_DigestUpdate(hash,buffer,(size_t)got)!=1) {
      EVP_MD_CTX_free(hash); { Pad2HealthSetError(c,"hash update failed",0); return 0; }
    }
    done+=(uint64_t)got;
  }
  int ok=EVP_DigestFinal_ex(hash,out,&length)==1 && length==32;
  EVP_MD_CTX_free(hash);
  if(!ok){ Pad2HealthSetError(c,"hash final failed",0); return 0; }
  return 1;
}
static int Pad2HealthHex(char value) {
  if(value>='0' && value<='9')return value-'0';
  if(value>='a' && value<='f')return value-'a'+10;
  if(value>='A' && value<='F')return value-'A'+10;
  return -1;
}
static int Pad2HealthPin(PAD2_LINUX_ESP_CONTEXT *c, const char *path,
                         const char *sha, int executable, int *out) {
  *out=-1;
  if(!path || !sha || strlen(sha)!=64){ Pad2HealthSetError(c,"expected checker hash required",0); return 0; }
  uint8_t expected[32],actual[32];
  for(unsigned i=0;i<32;i++) {
    int a=Pad2HealthHex(sha[2*i]),b=Pad2HealthHex(sha[2*i+1]);
    if(a<0 || b<0){ Pad2HealthSetError(c,"invalid checker hash",0); return 0; }
    expected[i]=(uint8_t)((a<<4)|b);
  }
  int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
  struct stat st;
  if(fd<0){ Pad2HealthSetError(c,"checker must be a trusted bounded root-owned regular file",errno); return 0; }
  if(fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_nlink!=1 || st.st_uid!=0 ||
     (st.st_mode&0022) || st.st_size<4 || st.st_size>16*1024*1024) {
    close(fd);{ Pad2HealthSetError(c,"checker must be a trusted bounded root-owned regular file",0); return 0; }
  }
  if(flock(fd,LOCK_SH|LOCK_NB)) { int saved=errno;close(fd);{ Pad2HealthSetError(c,"checker lock unavailable",saved); return 0; } }
  if(!Pad2HealthHash(c,fd,(uint64_t)st.st_size,actual)) { close(fd);return 0; }
  if(memcmp(expected,actual,32)) { close(fd);{ Pad2HealthSetError(c,"checker hash mismatch",0); return 0; } }
  uint8_t magic[4];
  if(executable && (pread(fd,magic,4,0)!=4 || memcmp(magic,"\177ELF",4))) {
    close(fd);{ Pad2HealthSetError(c,"FAT checker must be an ELF executable",0); return 0; }
  }
  *out=fd;return 1;
}
static int Pad2HealthTime(PAD2_LINUX_ESP_CONTEXT *c, double *out) {
  struct timespec now;
  if(clock_gettime(CLOCK_MONOTONIC,&now)){ Pad2HealthSetError(c,"monotonic clock unavailable",errno); return 0; }
  *out=(double)now.tv_sec+(double)now.tv_nsec/1000000000.0;return 1;
}
static void Pad2HealthReap(pid_t child, int *status) {
  while(waitpid(child,status,0)<0 && errno==EINTR) {}
}
/* The child waits at a socket gate until a pidfd exists. If pidfd_open fails,
 * closing the gate cancels before exec. Signals use the owned pidfd, never a
 * numeric PID which another SIGCHLD consumer might have reaped/reused. */
static int Pad2HealthChild(PAD2_LINUX_ESP_CONTEXT *c, int execfd,
                           char *const args[], int inherited,
                           PAD2_LINUX_ESP_HEALTH_RESULT *result, int *exitcode) {
  struct sigaction disposition;
  if(sigaction(SIGCHLD,NULL,&disposition) || disposition.sa_handler!=SIG_DFL ||
     (disposition.sa_flags&SA_NOCLDWAIT)) {
    Pad2HealthSetError(c,"health child requires default SIGCHLD ownership",0);return 0;
  }
  double started=0,now=0;
  if(!Pad2HealthTime(c,&started))return 0;
  int gate[2];
  if(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,gate)){ Pad2HealthSetError(c,"health child gate unavailable",errno); return 0; }
  pid_t child=fork();
  if(child<0) { int saved=errno;close(gate[0]);close(gate[1]);{ Pad2HealthSetError(c,"health process creation failed",saved); return 0; } }
  if(!child) {
    close(gate[0]);char permit=0;ssize_t n;
    do n=read(gate[1],&permit,1);while(n<0 && errno==EINTR);
    close(gate[1]);
    if(n!=1 || permit!=1)_exit(125);
    if(fcntl(inherited,F_SETFD,0)<0 || dup2(STDERR_FILENO,STDOUT_FILENO)<0)_exit(126);
    char *const env[]={"PATH=/usr/bin:/bin","LC_ALL=C",NULL};
    if(execfd>=0)fexecve(execfd,args,env);else execve("/usr/bin/python3",args,env);
    _exit(127);
  }
  close(gate[1]);
  int pidfd=(int)syscall(SYS_pidfd_open,child,0),status=0;
  if(pidfd<0) {
    int saved=errno;close(gate[0]);Pad2HealthReap(child,&status);
    { Pad2HealthSetError(c,"health child pidfd unavailable",saved); return 0; }
  }
  char permit=1;ssize_t sent;
  do sent=send(gate[0],&permit,1,MSG_NOSIGNAL);while(sent<0 && errno==EINTR);
  int send_error=sent<0?errno:0;close(gate[0]);
  if(sent!=1) {
    (void)syscall(SYS_pidfd_send_signal,pidfd,SIGKILL,NULL,0);
    Pad2HealthReap(child,&status);close(pidfd);
    { Pad2HealthSetError(c,"health child gate failed",send_error); return 0; }
  }
  for(;;) {
    pid_t waited=waitpid(child,&status,WNOHANG);
    if(waited==child)break;
    if(waited<0 && errno!=EINTR) {
      int saved=errno;
      (void)syscall(SYS_pidfd_send_signal,pidfd,SIGKILL,NULL,0);
      Pad2HealthReap(child,&status);close(pidfd);
      Pad2HealthSetError(c,"health process wait failed",saved);return 0;
    }
    if(!Pad2HealthTime(c,&now)) {
      (void)syscall(SYS_pidfd_send_signal,pidfd,SIGKILL,NULL,0);
      Pad2HealthReap(child,&status);close(pidfd);return 0;
    }
    if(now-started>60) {
      result->TimedOut=1;
      (void)syscall(SYS_pidfd_send_signal,pidfd,SIGKILL,NULL,0);
      Pad2HealthReap(child,&status);close(pidfd);
      { Pad2HealthSetError(c,"health checker timed out",0); return 0; }
    }
    usleep(100000);
  }
  close(pidfd);
  if(!WIFEXITED(status)) {
    result->ChildSignal=WIFSIGNALED(status)?WTERMSIG(status):0;
    { Pad2HealthSetError(c,"health checker terminated by signal",0); return 0; }
  }
  *exitcode=WEXITSTATUS(status);return 1;
}
static int Pad2HealthMount(PAD2_LINUX_ESP_CONTEXT *c, int guard,
                           const char *target, PAD2_LINUX_ESP_HEALTH_RESULT *result) {
  char file[64],device[64];snprintf(file,sizeof(file),"/proc/self/fd/%d",guard);
  snprintf(device,sizeof(device),"%u:%u",major(c->PartitionStat.st_rdev),minor(c->PartitionStat.st_rdev));
  char *const args[]={"/usr/bin/python3","-I",file,"--device-number",device,"--target",(char*)target,"--phase","quiescent",NULL};
  int exitcode=0;
  if(!Pad2HealthChild(c,-1,args,guard,result,&exitcode))return 0;
  if(exitcode!=0){ Pad2HealthSetError(c,"quiescent mount observation failed",0); return 0; }
  return 1;
}
static int Pad2LinuxEspHealth(PAD2_LINUX_ESP_CONTEXT *c,
    const PAD2_LINUX_ESP_HEALTH_CONFIG *config, PAD2_LINUX_ESP_HEALTH_RESULT *result) {
  if(!result){ Pad2HealthSetError(c,"health result required",0); return 0; }
  memset(result,0,sizeof(*result));
  if(c->Failed)return 0;
  if(!c->Ready || c->ExpectedReadOnly!=1 || !c->PartitionClaim || !config || !config->Guard || !config->GuardSha256 ||
     !config->Checker || !config->CheckerSha256 || !config->MountTarget)
    { Pad2HealthSetError(c,"health requires a protected context with an exclusive partition claim",0); return 0; }
  if(!Pad2LinuxEspRevalidate(c))return 0;
  int guard=-1,checker=-1,ok=0;
  result->Phase=Pad2HealthPinHelpers;
  if(!Pad2HealthPin(c,config->Guard,config->GuardSha256,0,&guard) ||
     !Pad2HealthPin(c,config->Checker,config->CheckerSha256,1,&checker))goto done;
  result->Phase=Pad2HealthMountBefore;
  if(!Pad2HealthMount(c,guard,config->MountTarget,result))goto done;
  result->Phase=Pad2HealthFatProfile;
  const PAD2_ESP_IDENTITY *e=&c->Expected;
  uint64_t bytes=e->BlockCount*e->BlockBytes;
  uint8_t header[512];
  if(pread(c->PartitionFd,header,sizeof(header),0)!=(ssize_t)sizeof(header)) { Pad2HealthSetError(c,"FAT header read failed",0);goto done; }
  uint32_t sector=Pad2Lo16(header+11),sectors=Pad2Lo32(header+32),track=Pad2Lo16(header+24);
  uint64_t volume=(uint64_t)sector*sectors;
  if(memcmp(header+82,"FAT32   ",8) || sector!=e->BlockBytes || !sectors || Pad2Lo16(header+19) || volume>bytes ||
     (volume!=bytes && (!track || track>63 || bytes-volume>=(uint64_t)track*sector))) {
    Pad2HealthSetError(c,"FAT32 extent/profile mismatch",0);goto done;
  }
  uint8_t before[32],after[32];
  result->Phase=Pad2HealthHashBefore;
  if(!Pad2HealthHash(c,c->PartitionFd,bytes,before))goto done;
  result->Phase=Pad2HealthChecker;
  char fdpath[64];snprintf(fdpath,sizeof(fdpath),"/proc/self/fd/%d",c->PartitionFd);
  char *const args[]={"fsck.fat","-n",fdpath,NULL};int exitcode=0;
  if(!Pad2HealthChild(c,checker,args,c->PartitionFd,result,&exitcode))goto done;
  result->ChildExitValid=1;result->ChildExit=exitcode;
  result->Phase=Pad2HealthHashAfter;
  if(!Pad2HealthHash(c,c->PartitionFd,bytes,after))goto done;
  if(memcmp(before,after,32)) { Pad2HealthSetError(c,"volume changed during health observation",0);goto done; }
  result->VolumeHashesMatch=1;
  result->Phase=Pad2HealthMountAfter;
  if(!Pad2HealthMount(c,guard,config->MountTarget,result))goto done;
  if(exitcode!=0) { Pad2HealthSetError(c,"filesystem not clean or checker failed; no repair requested",0);goto done; }
  result->Phase=Pad2HealthRevalidate;
  if(!Pad2LinuxEspRevalidate(c))goto done;
  result->Phase=Pad2HealthComplete;result->Completed=1;ok=1;
done:
  if(guard>=0)close(guard);
  if(checker>=0)close(checker);
  return ok;
}
#endif

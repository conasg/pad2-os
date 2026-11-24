/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Opaque bounded checkpoint relay for a trusted namespace init. No device,
 * journal or publication authority. The caller must supply its original
 * unnamed parent socket/lifeline and the exact owned worker socket/pidfd.
 * Parent credentials are PID zero inside the namespace: that value alone is
 * NOT authentication. Only the fixed supervised construction may use this.
 */
#ifndef PAD2_NAMESPACE_RELAY_H
#define PAD2_NAMESPACE_RELAY_H
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum { Pad2RelayWorkerExit=1, Pad2RelayParentExit, Pad2RelayTimeout,
       Pad2RelayFrameError, Pad2RelayIoError, Pad2RelayInputError, Pad2RelayWorkerClosed };
typedef struct {
  unsigned Reason, Phase, Requests, Acknowledgements;
  int SystemError;
} PAD2_NAMESPACE_RELAY_RESULT;
typedef struct {int Fd;pid_t Creator;dev_t Device;ino_t Inode;int Ready;} PAD2_RELAY_SOCKET;

static int Pad2RelayTime(uint64_t *ms){
  struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t)||t.tv_sec<0)return 0;
  *ms=(uint64_t)t.tv_sec*1000+(uint64_t)t.tv_nsec/1000000;return 1;
}
static int Pad2RelaySocket(int fd){
  int type=0,credentials=0;socklen_t n=sizeof(type);
  if(getsockopt(fd,SOL_SOCKET,SO_TYPE,&type,&n)||type!=SOCK_SEQPACKET)return 0;
  n=sizeof(credentials);if(getsockopt(fd,SOL_SOCKET,SO_PASSCRED,&credentials,&n)||credentials!=1)return 0;
  struct sockaddr_storage address;n=sizeof(address);
  if(getsockname(fd,(struct sockaddr*)&address,&n)||address.ss_family!=AF_UNIX||n!=sizeof(sa_family_t))return 0;
  n=sizeof(address);if(getpeername(fd,(struct sockaddr*)&address,&n)||address.ss_family!=AF_UNIX||n!=sizeof(sa_family_t))return 0;
  int flags=fcntl(fd,F_GETFL);return flags>=0&&!fcntl(fd,F_SETFL,flags|O_NONBLOCK);
}
/* Pin before any application traffic. SO_PASSCRED sockets can subsequently
 * acquire kernel autobind names; that must not turn a pre-bound socket into
 * an accepted origin or race a worker's first request against validation. */
static int Pad2RelayPinSocket(int fd,PAD2_RELAY_SOCKET *out){
  memset(out,0,sizeof(*out));struct stat st;
  if(!Pad2RelaySocket(fd)||fstat(fd,&st)||!S_ISSOCK(st.st_mode))return 0;
  out->Fd=fd;out->Creator=getpid();out->Device=st.st_dev;out->Inode=st.st_ino;out->Ready=1;return 1;
}
static int Pad2RelaySocketMatches(const PAD2_RELAY_SOCKET *s){
  struct stat st;return s&&s->Ready&&s->Creator==getpid()&&!fstat(s->Fd,&st)&&
    S_ISSOCK(st.st_mode)&&st.st_dev==s->Device&&st.st_ino==s->Inode;
}

/* Close ALL imported rights even when another check will reject the packet.
 * Nothing received here can become a process, namespace, device or lock handle.
 */
static ssize_t Pad2RelayReceive(int fd,pid_t sender,uint8_t bytes[8192]){
  union { struct cmsghdr Align; uint8_t Bytes[CMSG_SPACE(sizeof(struct ucred))+CMSG_SPACE(253*sizeof(int))]; } control;
  struct iovec io={.iov_base=bytes,.iov_len=8192};
  struct msghdr message={.msg_iov=&io,.msg_iovlen=1,.msg_control=control.Bytes,.msg_controllen=sizeof(control.Bytes)};
  ssize_t n=recvmsg(fd,&message,MSG_DONTWAIT|MSG_CMSG_CLOEXEC);
  if(n<0)return n;
  unsigned count=0;int bad=0;struct ucred credentials={0};
  for(struct cmsghdr*c=CMSG_FIRSTHDR(&message);c;c=CMSG_NXTHDR(&message,c)){
    if(c->cmsg_len<CMSG_LEN(0)){bad=1;break;}
    size_t size=c->cmsg_len-CMSG_LEN(0);
    if(c->cmsg_level==SOL_SOCKET&&c->cmsg_type==SCM_RIGHTS){
      bad=1;for(size_t at=0;at+sizeof(int)<=size;at+=sizeof(int)){int imported;memcpy(&imported,(uint8_t*)CMSG_DATA(c)+at,sizeof(imported));close(imported);}
    }else if(c->cmsg_level==SOL_SOCKET&&c->cmsg_type==SCM_CREDENTIALS&&size==sizeof(credentials)){
      memcpy(&credentials,CMSG_DATA(c),sizeof(credentials));++count;
    }else bad=1;
  }
  if(n<=0||n>8192||message.msg_flags&(MSG_TRUNC|MSG_CTRUNC)||bad||count!=1||
     credentials.pid!=sender||credentials.uid!=0||credentials.gid!=0){errno=EPROTO;return -1;}
  return n;
}

/* Four phases: worker request -> parent -> parent ack -> worker. Endpoint
 * JSON/session/serial/digest checks remain at both ends, not in this proxy.
 * A fresh bounded round-trip deadline is not a hard bound on kernel I/O.
 */
static int Pad2NamespaceRelay(const PAD2_RELAY_SOCKET *parent,int parent_pidfd,
    const PAD2_RELAY_SOCKET *local,int worker_pidfd,pid_t worker,unsigned timeout_ms,
    PAD2_NAMESPACE_RELAY_RESULT *result){
  if(!result)return 0;memset(result,0,sizeof(*result));
  if(getpid()!=1||geteuid()!=0||getegid()!=0||worker<=1||!timeout_ms||timeout_ms>60000||
     parent_pidfd<0||worker_pidfd<0||!Pad2RelaySocketMatches(parent)||!Pad2RelaySocketMatches(local)){
    result->Reason=Pad2RelayInputError;return 0;
  }
  int parent_socket=parent->Fd,worker_socket=local->Fd;
  uint64_t now=0,deadline=0;if(!Pad2RelayTime(&now)){result->Reason=Pad2RelayIoError;result->SystemError=errno;return 0;}deadline=now+timeout_ms;
  uint8_t packet[8192];size_t length=0;unsigned phase=0;
  for(;;){
    result->Phase=phase;
    if(!Pad2RelayTime(&now)){result->Reason=Pad2RelayIoError;break;}
    if(now>=deadline){result->Reason=Pad2RelayTimeout;break;}
    int receiving=(phase==0||phase==2),fd=(phase==0||phase==3)?worker_socket:parent_socket;
    struct pollfd p[4]={{.fd=parent_pidfd,.events=POLLIN},{.fd=worker_pidfd,.events=POLLIN},{.fd=fd,.events=receiving?POLLIN:POLLOUT},{.fd=fd==worker_socket?parent_socket:worker_socket,.events=0}};
    int ready=poll(p,4,(int)(deadline-now));
    if(ready<0){if(errno==EINTR)continue;result->Reason=Pad2RelayIoError;break;}
    if(!ready){result->Reason=Pad2RelayTimeout;break;}
    if(p[0].revents){result->Reason=Pad2RelayParentExit;return 0;}
    if(p[1].revents){result->Reason=Pad2RelayWorkerExit;return 1;}
    if(phase==0&&(p[2].revents&POLLHUP)&&!p[3].revents){
      result->Reason=Pad2RelayWorkerClosed;return 1; /* Caller must still reap. */
    }
    if((p[2].revents|p[3].revents)&(POLLERR|POLLHUP|POLLNVAL)){result->Reason=Pad2RelayIoError;result->SystemError=EPIPE;return 0;}
    if(!(p[2].revents&(receiving?POLLIN:POLLOUT)))continue;
    ssize_t n=receiving?Pad2RelayReceive(fd,phase==0?worker:0,packet):send(fd,packet,length,MSG_DONTWAIT|MSG_NOSIGNAL);
    if(n<0){if(errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR)continue;result->Reason=errno==EPROTO?Pad2RelayFrameError:Pad2RelayIoError;break;}
    if(receiving)length=(size_t)n;
    else if((size_t)n!=length){result->Reason=Pad2RelayIoError;errno=EIO;break;}
    if(phase==1)++result->Requests;
    if(phase==3){++result->Acknowledgements;phase=0;if(!Pad2RelayTime(&now)){result->Reason=Pad2RelayIoError;break;}deadline=now+timeout_ms;}
    else ++phase;
  }
  result->SystemError=errno;return 0;
}
#endif

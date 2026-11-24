/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * VM-only fixed-profile facade over the owned namespace supervisor.
 */
#define _GNU_SOURCE
#include "../Pad2LinuxNamespaceSupervisor.h"
void *Pad2VmRelayStart(int socket,const char *mode,const char *root,const char *session,unsigned timeout){
  char model[64]={0};int fd=open("/proc/device-tree/model",O_RDONLY|O_CLOEXEC);if(fd<0)return NULL;
  ssize_t n=read(fd,model,sizeof(model)-1);close(fd);if(n<=0||strcmp(model,"linux,dummy-virt"))return NULL;
  return Pad2SupervisorCreate(socket,mode,root,session,timeout);
}
int Pad2VmRelayHandle(void *s){return Pad2SupervisorHandle(s);}
int Pad2VmRelayResume(void *s){return Pad2SupervisorResume(s);}
int Pad2VmRelayFinish(void *s,int terminate,int*out){return Pad2SupervisorFinish(s,terminate,out);}

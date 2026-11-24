/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * VM-only owner-death fixture. Explicitly changes partition protection outside
 * the API and leaves a test mount behind so the guest can study cleanup races.
 * Never install or invoke on a physical device.
 */
#define _GNU_SOURCE
#include <assert.h>
#include <sys/wait.h>
#include <sys/mount.h>
#include <sched.h>
#include "../Pad2LinuxEspContext.h"
int main(int argc,char**argv){
  assert(argc==2);assert(!strcmp(argv[1],"mounted")||!strcmp(argv[1],"unmounted")||!strcmp(argv[1],"normal-ro")||!strcmp(argv[1],"private-mounted"));
  char model[128]={0},serial[128]={0},parent[PATH_MAX];int fd=open("/proc/device-tree/model",O_RDONLY);assert(fd>=0&&read(fd,model,sizeof(model)-1)>0);close(fd);assert(!strcmp(model,"linux,dummy-virt"));
  fd=open("/sys/block/vda/serial",O_RDONLY);assert(fd>=0);ssize_t n=read(fd,serial,sizeof(serial)-1);close(fd);size_t length=strlen("PAD2_IDENTITY_ONLY");assert((n==(ssize_t)length||(n==(ssize_t)length+1&&serial[n-1]=='\n'))&&!memcmp(serial,"PAD2_IDENTITY_ONLY",length));assert(realpath("/sys/class/block/vda",parent));
  PAD2_ESP_IDENTITY expected={.BlockBytes=4096,.DiskLastBlock=133153,.PartitionNumber=1,.FirstBlock=2048,.BlockCount=131072,
    .DiskGuid={0xca,0x12,0xb0,0xc8,0x13,0xb2,0x5d,0x4a,0x96,0xd1,0x5f,0x80,0xd8,0xbb,0xd4,0xea},
    .PartitionGuid={0xa4,0xc0,0xac,0x38,0x83,0xfc,0x7b,0x4c,0xa1,0xa0,0x54,0xab,0xbf,0x68,0x38,0x19}};
  PAD2_LINUX_ESP_CONTEXT c;Pad2LinuxEspInit(&c);assert(Pad2LinuxEspOpen(&c,"/dev/vda1",parent,&expected,Pad2LinuxEspExclusiveOwner,0));
  if(strcmp(argv[1],"normal-ro")){int zero=0;assert(ioctl(c.PartitionFd,BLKROSET,&zero)==0);}
  if(!strcmp(argv[1],"private-mounted")){assert(unshare(CLONE_NEWNS)==0);assert(mount(NULL,"/",NULL,MS_REC|MS_PRIVATE,NULL)==0);}
  if(!strcmp(argv[1],"mounted")||!strcmp(argv[1],"private-mounted")){
    pid_t child=fork();assert(child>=0);if(!child){execl("/bin/mount","mount","-t","vfat","-o","rw,nosuid,nodev,noexec,flush","/dev/vda1","/boot",NULL);_exit(127);}
    int status;assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
  }
  fd=open("/run/probe-owner-ready",O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);assert(fd>=0);assert(write(fd,"ready\n",6)==6);close(fd);
  for(;;)pause(); /* The VM parent intentionally sends SIGKILL, not graceful exit. */
}

/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * VM-only syscall fault injection around the real reusable protection guard.
 * Confined to the fixed disposable virtual device. No payload writes.
 */
#define _GNU_SOURCE
#include <sys/ioctl.h>
#include <errno.h>
static int Fault, Changed, Reads;
static int ProbeIoctl(int fd, unsigned long request, void *arg);
#define ioctl(fd,request,arg) ProbeIoctl((fd),(request),(void*)(arg))
#include "../Pad2LinuxEspProtection.h"
#undef ioctl
#include <assert.h>

static int ProbeIoctl(int fd, unsigned long request, void *arg) {
  if(request==BLKROGET && Fault==6 && !Changed) {errno=EIO;return -1;}
  if(request==BLKROSET && Fault) {
    if(Fault==1) {errno=EIO;return -1;}
    int rc=ioctl(fd,request,arg);if(rc)return rc;
    Changed=1;
    if(Fault==2) {errno=EIO;return -1;}
    return 0;
  }
  if(request==BLKROGET && Changed) {
    ++Reads;
    if(Fault==3 && Reads==1) {errno=EIO;return -1;}
    if((Fault==4 && Reads==1)||(Fault==5 && Reads==2)) {*(int*)arg=0;return 0;}
  }
  return ioctl(fd,request,arg);
}
static PAD2_ESP_IDENTITY Expected={.BlockBytes=4096,.DiskLastBlock=133153,
  .PartitionNumber=1,.FirstBlock=2048,.BlockCount=131072,
  .DiskGuid={0xca,0x12,0xb0,0xc8,0x13,0xb2,0x5d,0x4a,0x96,0xd1,0x5f,0x80,0xd8,0xbb,0xd4,0xea},
  .PartitionGuid={0xa4,0xc0,0xac,0x38,0x83,0xfc,0x7b,0x4c,0xa1,0xa0,0x54,0xab,0xbf,0x68,0x38,0x19}};
int main(void) {
  char model[64]={0},serial[64]={0},parent[PATH_MAX];
  int fd=open("/proc/device-tree/model",O_RDONLY);assert(fd>=0&&read(fd,model,sizeof(model)-1)>0);close(fd);
  assert(!strcmp(model,"linux,dummy-virt"));
  fd=open("/sys/block/vda/serial",O_RDONLY);assert(fd>=0);ssize_t n=read(fd,serial,sizeof(serial)-1);close(fd);
  size_t len=strlen("PAD2_IDENTITY_ONLY");assert((n==(ssize_t)len||(n==(ssize_t)len+1&&serial[n-1]=='\n'))&&!memcmp(serial,"PAD2_IDENTITY_ONLY",len));
  assert(realpath("/sys/class/block/vda",parent));
  int disk=open("/dev/vda",O_RDONLY|O_CLOEXEC),part=open("/dev/vda1",O_RDONLY|O_CLOEXEC);assert(disk>=0&&part>=0);
  int zero=0;assert(ioctl(disk,BLKROSET,&zero)==0);
  for(int scenario=1;scenario<=6;scenario++) {
    int zero=0;assert(ioctl(part,BLKROSET,&zero)==0);
    PAD2_LINUX_ESP_CONTEXT c;Pad2LinuxEspInit(&c);
    assert(Pad2LinuxEspOpenExpectedProtection(&c,"/dev/vda1",parent,&Expected,Pad2LinuxEspExclusiveOwner,1,0));
    int owner=c.ParentFd;Fault=scenario;Changed=Reads=0;
    PAD2_ESP_PROTECTION_RESULT r;
    assert(!Pad2LinuxEspProtectClaimed(&c,&r));
    assert(r.Action==Pad2EspProtectionFailed && c.Failed && c.ParentFd==owner && c.Ready);
    assert(r.MutationAttempted==(scenario!=6));
    if(scenario==1||scenario==2)assert(r.Error.SystemError==EIO);
    if(scenario==2)assert(r.ReadOnlyObserved==1);
    if(scenario==3)assert(r.ReadOnlyObserved==-1 && r.Error.SystemError==EIO);
    if(scenario==4)assert(r.ReadOnlyObserved==0);
    if(scenario==5)assert(r.ReadOnlyObserved==1 && c.ExpectedReadOnly==1);
    Fault=0;int actual=-1;assert(ioctl(part,BLKROGET,&actual)==0);
    assert(actual==((scenario==1||scenario==6)?0:1));
    int competitor=open("/dev/vda",O_RDONLY|O_CLOEXEC);assert(competitor>=0);
    assert(flock(competitor,LOCK_SH|LOCK_NB)<0&&errno==EWOULDBLOCK);close(competitor);
    PAD2_LINUX_ESP_ERROR first=c.Error;
    assert(!Pad2LinuxEspRevalidate(&c)&&!memcmp(&first,&c.Error,sizeof(first)));
    Pad2LinuxEspClose(&c);int one=1;assert(ioctl(part,BLKROSET,&one)==0);
    printf("PAD2 PROTECTION FAULT CASE %d actual_ro=%d mutation_attempted=%d retained_owner=1\n",scenario,actual,r.MutationAttempted);fflush(stdout);
  }
  int one=1;assert(ioctl(disk,BLKROSET,&one)==0);close(disk);close(part);
  puts("PAD2_PROTECTION_FAULT_RESULT {\"status\":\"PASS\",\"cases\":6,\"scope\":\"VM-only syscall injection: failed/no-effect and failed/effective writes, unreadable or mismatched readback, final validation and preflight failure; no success on ambiguity\"}");
  return 0;
}

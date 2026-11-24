/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * VM-only context qualification. No data writes or protection changes.
 */
#define _GNU_SOURCE
#include <assert.h>
#include <sys/wait.h>
#include "../Pad2LinuxEspContext.h"
static unsigned Cases;
static void passed(const char *name) { printf("PAD2 OWNER CONTEXT CASE %s\n",name); fflush(stdout); ++Cases; }
static int execute(char *const args[], int inherited) {
  pid_t pid=fork(); assert(pid>=0);
  if (!pid) {
    if (inherited>=0) assert(fcntl(inherited,F_SETFD,0)==0);
    execv(args[0],args); _exit(127);
  }
  int status; while(waitpid(pid,&status,0)<0)assert(errno==EINTR);
  assert(WIFEXITED(status)); return WEXITSTATUS(status);
}
static void conflict(int operation) {
  int fd=open("/dev/vda",O_RDONLY|O_CLOEXEC); assert(fd>=0);
  assert(flock(fd,operation|LOCK_NB)<0 && errno==EWOULDBLOCK); close(fd);
}
static unsigned descriptors(void) {
  DIR *d=opendir("/proc/self/fd");assert(d);unsigned count=0;struct dirent *e;
  while((e=readdir(d)))if(strcmp(e->d_name,".")&&strcmp(e->d_name,".."))++count;
  closedir(d);return count;
}
static size_t witness_bytes(void) {
  struct stat st;assert(stat("/run/pad2-udev-witness",&st)==0);return (size_t)st.st_size;
}
int main(int argc,char **argv) {
  char model[128]={0},serial[128]={0},parent[PATH_MAX];
  int fd=open("/proc/device-tree/model",O_RDONLY);assert(fd>=0);assert(read(fd,model,sizeof(model)-1)>0);close(fd);assert(!strcmp(model,"linux,dummy-virt"));
  fd=open("/sys/block/vda/serial",O_RDONLY);assert(fd>=0);ssize_t serial_bytes=read(fd,serial,sizeof(serial)-1);close(fd);
  size_t expected_serial=strlen("PAD2_IDENTITY_ONLY");
  assert(serial_bytes==(ssize_t)expected_serial || (serial_bytes==(ssize_t)expected_serial+1 && serial[serial_bytes-1]=='\n'));
  assert(!memcmp(serial,"PAD2_IDENTITY_ONLY",expected_serial));
  printf("PAD2 VM SERIAL FIELD BYTES %zd\n",serial_bytes);
  assert(realpath("/sys/class/block/vda",parent));
  PAD2_ESP_IDENTITY expected={.BlockBytes=4096,.DiskLastBlock=133153,.PartitionNumber=1,.FirstBlock=2048,.BlockCount=131072,
    .DiskGuid={0xca,0x12,0xb0,0xc8,0x13,0xb2,0x5d,0x4a,0x96,0xd1,0x5f,0x80,0xd8,0xbb,0xd4,0xea},
    .PartitionGuid={0xa4,0xc0,0xac,0x38,0x83,0xfc,0x7b,0x4c,0xa1,0xa0,0x54,0xab,0xbf,0x68,0x38,0x19}};
  PAD2_LINUX_ESP_CONTEXT c;
  Pad2LinuxEspInit(&c);
  if(argc==2) {
    assert(!strcmp(argv[1],"--event"));
    assert(Pad2LinuxEspOpen(&c,"/dev/vda1",parent,&expected,Pad2LinuxEspExclusiveOwner,0));
    size_t before=witness_bytes();
    char *trigger[]={"/usr/bin/udevadm","trigger","--action=change","/sys/class/block/vda1",NULL};
    assert(execute(trigger,-1)==0);sleep(1);assert(witness_bytes()==before);
    assert(Pad2LinuxEspRevalidate(&c));conflict(LOCK_SH);
    Pad2LinuxEspClose(&c);
    puts("PAD2 OWNER EVENT HELD: rule deferred; same-context revalidation succeeded without downgrading lock");return 0;
  }
  assert(argc==1);
  unsigned baseline=descriptors();
  assert(Pad2LinuxEspOpen(&c,"/dev/vda1",parent,&expected,Pad2LinuxEspSharedObserver,0));
  passed("shared-observer-open");
  int original_parent=c.ParentFd,original_part=c.PartitionFd;
  assert((fcntl(original_parent,F_GETFL)&O_ACCMODE)==O_RDONLY && (fcntl(original_part,F_GETFL)&O_ACCMODE)==O_RDONLY);
  assert((fcntl(original_parent,F_GETFD)&FD_CLOEXEC) && (fcntl(original_part,F_GETFD)&FD_CLOEXEC));
  for(unsigned i=0;i<20;i++)assert(Pad2LinuxEspRevalidate(&c) && c.ParentFd==original_parent && c.PartitionFd==original_part);
  passed("revalidation-retains-readonly-cloexec-descriptors");conflict(LOCK_EX);passed("shared-observer-blocks-competing-exclusive-owner");
  Pad2LinuxEspClose(&c);assert(fcntl(original_parent,F_GETFD)<0 && errno==EBADF);assert(fcntl(original_part,F_GETFD)<0 && errno==EBADF);
  assert(descriptors()==baseline);passed("close-releases-owned-descriptors-and-locks");
  Pad2LinuxEspInit(&c);assert(Pad2LinuxEspOpen(&c,"/dev/vda1",parent,&expected,Pad2LinuxEspExclusiveOwner,0));
  for(unsigned i=0;i<20;i++)assert(Pad2LinuxEspRevalidate(&c));
  conflict(LOCK_SH);conflict(LOCK_EX);passed("exclusive-owner-revalidates-without-second-lock-or-downgrade");
  char *inspect[]={"/inspect","/dev/vda1",parent,"4096","133153","1","2048","131072","c8b012ca-b213-4a5d-96d1-5f80d8bbd4ea","38acc0a4-fc83-4c7b-a1a0-54abbf683819",NULL};
  assert(execute(inspect,-1)==2);passed("independent-observer-still-refuses-exclusive-owner");
  int retained_parent=c.ParentFd,retained_part=c.PartitionFd;
  assert(!Pad2LinuxEspOpen(&c,"/dev/vda1",parent,&expected,Pad2LinuxEspExclusiveOwner,0));
  assert(c.Error.Code==Pad2LinuxEspStateError && c.Failed && c.ParentFd==retained_parent && c.PartitionFd==retained_part);
  assert(!Pad2LinuxEspRevalidate(&c));conflict(LOCK_SH);assert(fcntl(retained_parent,F_GETFD)>=0);
  passed("structured-sticky-error-retains-owner-for-cleanup");
  Pad2LinuxEspClose(&c);assert(c.Error.Code==Pad2LinuxEspStateError && descriptors()==baseline);
  Pad2LinuxEspInit(&c);assert(Pad2LinuxEspOpen(&c,"/dev/vda1",parent,&expected,Pad2LinuxEspExclusiveOwner,1));
  passed("exclusive-owner-and-partition-claim-open");
  char *mount[]={"/bin/mount","-t","vfat","-o","ro","/dev/vda1","/boot",NULL};
  assert(execute(mount,-1)!=0);assert(Pad2LinuxEspRevalidate(&c));passed("claim-refuses-filesystem-mount-without-losing-binding");
  char path[64];snprintf(path,sizeof(path),"/proc/self/fd/%d",c.PartitionFd);char *check[]={"/fsck.fat","-n",path,NULL};
  assert(execute(check,c.PartitionFd)==0);conflict(LOCK_SH);assert(Pad2LinuxEspRevalidate(&c));passed("no-repair-checker-preserves-parent-ownership");
  Pad2LinuxEspClose(&c);assert(execute(mount,-1)==0);char *unmount[]={"/bin/umount","/boot",NULL};assert(execute(unmount,-1)==0);
  passed("close-releases-partition-claim-for-normal-readonly-mount");
  for(unsigned i=0;i<40;i++) {
    Pad2LinuxEspInit(&c);PAD2_ESP_IDENTITY wrong=expected;wrong.DiskGuid[i%16]^=1;
    assert(!Pad2LinuxEspOpen(&c,"/dev/vda1",parent,&wrong,Pad2LinuxEspExclusiveOwner,0));
    assert(c.Failed && c.Error.Code==Pad2LinuxEspGptError && c.ParentFd==-1 && c.PartitionFd==-1 && !c.Before && !c.After);
    Pad2LinuxEspClose(&c);assert(descriptors()==baseline);
  }
  passed("forty-open-validation-errors-return-and-release-resources");
  Pad2LinuxEspInit(&c);PAD2_ESP_IDENTITY bad=expected;bad.DiskLastBlock=UINT64_MAX;
  assert(!Pad2LinuxEspOpen(&c,"/dev/vda1",parent,&bad,Pad2LinuxEspExclusiveOwner,0));assert(c.Error.Code==Pad2LinuxEspInputError && descriptors()==baseline);
  passed("overflow-profile-refused-before-device-ownership");
  fd=open("/dev/vda",O_RDONLY|O_CLOEXEC);assert(fd>=0 && flock(fd,LOCK_EX|LOCK_NB)==0);
  Pad2LinuxEspInit(&c);assert(!Pad2LinuxEspOpen(&c,"/dev/vda1",parent,&expected,Pad2LinuxEspExclusiveOwner,0));
  assert(c.Error.Code==Pad2LinuxEspLockError && c.ParentFd==-1 && c.PartitionFd==-1 && fcntl(fd,F_GETFD)>=0);
  close(fd);assert(descriptors()==baseline);passed("competing-owner-failure-does-not-close-other-owner");
  printf("PAD2_OWNER_CONTEXT_RESULT {\"status\":\"PASS\",\"cases\":%u,\"data_writes\":false,\"scope\":\"Read-only retained device context in guarded VM; no protection changes or full live updater\"}\n",Cases);
  return 0;
}

/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Read-only Linux ESP binding with retained ownership and returned errors.
 * Define _GNU_SOURCE before system headers. Init before Open; Close once done.
 * No mount, repair, write-enable, borrowed-fd adoption or update authorization.
 */
#ifndef PAD2_LINUX_ESP_CONTEXT_H
#define PAD2_LINUX_ESP_CONTEXT_H
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#include <linux/fs.h>
#include "Pad2EspIdentity.h"

typedef enum {
  Pad2LinuxEspNoError, Pad2LinuxEspInputError, Pad2LinuxEspIoError,
  Pad2LinuxEspLockError, Pad2LinuxEspBindingError,
  Pad2LinuxEspProtectionError, Pad2LinuxEspGptError, Pad2LinuxEspStateError,
  Pad2LinuxEspHealthError
} PAD2_LINUX_ESP_ERROR_CODE;
typedef enum { Pad2LinuxEspSharedObserver, Pad2LinuxEspExclusiveOwner } PAD2_LINUX_ESP_LOCK;
typedef struct {
  PAD2_LINUX_ESP_ERROR_CODE Code;
  int SystemError;
  unsigned GptCheck;
  const char *Message; /* Static string; survives Close. */
} PAD2_LINUX_ESP_ERROR;
typedef struct {
  int ParentFd, PartitionFd;
  pid_t OwnerPid;
  struct stat OwnerPidNamespace, OwnerMountNamespace;
  int Ready, Failed, OwnsResources;
  PAD2_LINUX_ESP_LOCK Lock;
  int PartitionClaim;
  int ExpectedReadOnly; /* Explicit observation policy; default Open requires 1. */
  int RecoveryOnly; /* Cleanup binding or retired original: no publication. */
  int CleanupSource; /* Original owner retired by explicit normal completion. */
  PAD2_ESP_IDENTITY Expected;
  struct stat ParentStat, PartitionStat;
  char ParentPath[PATH_MAX], PartitionPath[PATH_MAX];
  char ParentNode[PATH_MAX], PartitionNode[PATH_MAX];
  uint64_t DiskSequence;
  PAD2_GPT_WORK *Before, *After;
  PAD2_LINUX_ESP_ERROR Error;
} PAD2_LINUX_ESP_CONTEXT;

static void Pad2LinuxEspInit(PAD2_LINUX_ESP_CONTEXT *c) {
  memset(c, 0, sizeof(*c));
  c->ParentFd = c->PartitionFd = -1;
}
static void Pad2LinuxEspSetError(PAD2_LINUX_ESP_CONTEXT *c,
    PAD2_LINUX_ESP_ERROR_CODE code, const char *message, int system_error) {
  if (!c->Failed) {
    c->Error.Code = code;
    c->Error.SystemError = system_error;
    c->Error.Message = message;
  }
  c->Failed = 1;
}
/* Inherited descriptors retain their open-file-description locks. They do not
 * transfer coordinator authority into a worker process or another namespace.
 * Namespace identities are live process observations, never saved PID input.
 */
static int Pad2LinuxEspOwnerMatches(const PAD2_LINUX_ESP_CONTEXT *c) {
  struct stat pidns,mountns;
  return c && c->OwnerPid>0 && c->OwnerPid==getpid() &&
    !stat("/proc/thread-self/ns/pid",&pidns) && !stat("/proc/thread-self/ns/mnt",&mountns) &&
    pidns.st_dev==c->OwnerPidNamespace.st_dev && pidns.st_ino==c->OwnerPidNamespace.st_ino &&
    mountns.st_dev==c->OwnerMountNamespace.st_dev && mountns.st_ino==c->OwnerMountNamespace.st_ino;
}
static void Pad2LinuxEspClose(PAD2_LINUX_ESP_CONTEXT *c) {
  if (c->OwnsResources) {
    if (c->PartitionFd >= 0) close(c->PartitionFd);
    if (c->ParentFd >= 0) close(c->ParentFd);
    free(c->Before);
    free(c->After);
  }
  c->Before = c->After = NULL;
  c->ParentFd = c->PartitionFd = -1;
  c->Ready = c->OwnsResources = 0;
}
static int Pad2LinuxEspJoin(PAD2_LINUX_ESP_CONTEXT *c, char *out,
                            const char *base, const char *name) {
  int n = snprintf(out, PATH_MAX, "%s/%s", base, name);
  if (n < 0 || n >= PATH_MAX)
    { Pad2LinuxEspSetError(c, Pad2LinuxEspInputError, "sysfs path too long", 0); return 0; }
  return 1;
}
static int Pad2LinuxEspContent(PAD2_LINUX_ESP_CONTEXT *c, const char *base,
                               const char *name, char *out, size_t capacity) {
  char path[PATH_MAX];
  if (!Pad2LinuxEspJoin(c, path, base, name)) return 0;
  int fd = open(path, O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
  if (fd < 0) { Pad2LinuxEspSetError(c, Pad2LinuxEspIoError, "sysfs metadata unavailable", errno); return 0; }
  ssize_t n;
  do n = read(fd, out, capacity-1); while (n < 0 && errno == EINTR);
  int saved = n < 0 ? errno : 0;
  close(fd);
  if (n <= 0 || (size_t)n >= capacity-1)
    { Pad2LinuxEspSetError(c, Pad2LinuxEspIoError, "invalid sysfs metadata extent", saved); return 0; }
  out[n] = 0;
  if (out[n-1] == '\n') out[n-1] = 0;
  return 1;
}
static int Pad2LinuxEspNumber(PAD2_LINUX_ESP_CONTEXT *c, const char *text, uint64_t *out) {
  char *end = NULL;
  if (!*text || strspn(text, "0123456789") != strlen(text))
    { Pad2LinuxEspSetError(c, Pad2LinuxEspInputError, "invalid unsigned integer", 0); return 0; }
  errno = 0;
  unsigned long long value = strtoull(text, &end, 10);
  if (errno || !end || *end)
    { Pad2LinuxEspSetError(c, Pad2LinuxEspInputError, "invalid unsigned integer", errno); return 0; }
  *out = (uint64_t)value;
  return 1;
}
static int Pad2LinuxEspSysNumber(PAD2_LINUX_ESP_CONTEXT *c, const char *base,
                                const char *name, uint64_t *out) {
  char text[128];
  return Pad2LinuxEspContent(c, base, name, text, sizeof(text)) && Pad2LinuxEspNumber(c, text, out);
}
static int Pad2LinuxEspSysPath(PAD2_LINUX_ESP_CONTEXT *c, dev_t device, char *out) {
  char path[128];
  int n = snprintf(path, sizeof(path), "/sys/dev/block/%u:%u", major(device), minor(device));
  if (n < 0 || n >= (int)sizeof(path) || !realpath(path, out))
    { Pad2LinuxEspSetError(c, Pad2LinuxEspBindingError, "block sysfs binding missing", errno); return 0; }
  return 1;
}
static int Pad2LinuxEspNoHolders(PAD2_LINUX_ESP_CONTEXT *c, const char *base) {
  char path[PATH_MAX];
  if (!Pad2LinuxEspJoin(c, path, base, "holders")) return 0;
  DIR *dir = opendir(path);
  if (!dir) { Pad2LinuxEspSetError(c, Pad2LinuxEspIoError, "holder metadata unavailable", errno); return 0; }
  int found = 0, saved = 0;
  for (;;) {
    errno = 0;
    struct dirent *entry = readdir(dir);
    if (!entry) { saved = errno; break; }
    if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, "..")) { found = 1; break; }
  }
  closedir(dir);
  if (found || saved)
    { Pad2LinuxEspSetError(c, Pad2LinuxEspBindingError,
                            found ? "unexpected block-device holder" : "holder enumeration failed", saved); return 0; }
  return 1;
}
static int Pad2LinuxEspSysDevice(PAD2_LINUX_ESP_CONTEXT *c, const char *base, dev_t device) {
  char text[128], extra;
  unsigned ma, mi;
  if (!Pad2LinuxEspContent(c, base, "dev", text, sizeof(text))) return 0;
  if (sscanf(text, "%u:%u%c", &ma, &mi, &extra) != 2 || ma != major(device) || mi != minor(device))
    { Pad2LinuxEspSetError(c, Pad2LinuxEspBindingError, "sysfs device number mismatch", 0); return 0; }
  return 1;
}
static int Pad2LinuxEspNodeSame(PAD2_LINUX_ESP_CONTEXT *c, const char *path,
                               int fd, const struct stat *original) {
  struct stat current, node;
  if (fstat(fd, &current) || lstat(path, &node))
    { Pad2LinuxEspSetError(c, Pad2LinuxEspBindingError, "held node binding unavailable", errno); return 0; }
  if (!S_ISBLK(current.st_mode) || !S_ISBLK(node.st_mode) ||
      current.st_rdev != original->st_rdev || node.st_rdev != original->st_rdev ||
      current.st_dev != original->st_dev || current.st_ino != original->st_ino ||
      node.st_dev != original->st_dev || node.st_ino != original->st_ino)
    { Pad2LinuxEspSetError(c, Pad2LinuxEspBindingError, "held node binding changed", 0); return 0; }
  return 1;
}
static int Pad2LinuxEspBinding(PAD2_LINUX_ESP_CONTEXT *c) {
  char current[PATH_MAX], diskpath[PATH_MAX], parent[PATH_MAX];
  uint64_t number, start, count, sysro;
  const PAD2_ESP_IDENTITY *e = &c->Expected;
  if (!Pad2LinuxEspNodeSame(c,c->PartitionNode,c->PartitionFd,&c->PartitionStat) ||
      !Pad2LinuxEspNodeSame(c,c->ParentNode,c->ParentFd,&c->ParentStat) ||
      !Pad2LinuxEspSysPath(c,c->PartitionStat.st_rdev,current) ||
      !Pad2LinuxEspSysPath(c,c->ParentStat.st_rdev,diskpath)) return 0;
  if (strcmp(current,c->PartitionPath) || strcmp(diskpath,c->ParentPath))
    { Pad2LinuxEspSetError(c,Pad2LinuxEspBindingError,"open device/sysfs binding changed",0); return 0; }
  strcpy(parent,current);
  char *slash = strrchr(parent,'/');
  if (!slash) { Pad2LinuxEspSetError(c,Pad2LinuxEspBindingError,"invalid partition ancestry",0); return 0; }
  *slash = 0;
  if (strcmp(parent,c->ParentPath))
    { Pad2LinuxEspSetError(c,Pad2LinuxEspBindingError,"partition has unexpected physical parent",0); return 0; }
  if (!Pad2LinuxEspSysDevice(c,c->PartitionPath,c->PartitionStat.st_rdev) ||
      !Pad2LinuxEspSysDevice(c,c->ParentPath,c->ParentStat.st_rdev) ||
      !Pad2LinuxEspSysNumber(c,c->PartitionPath,"partition",&number)) return 0;
  if (number != e->PartitionNumber)
    { Pad2LinuxEspSetError(c,Pad2LinuxEspBindingError,"partition number or disk sequence changed",0); return 0; }
  if (!Pad2LinuxEspSysNumber(c,c->ParentPath,"diskseq",&number)) return 0;
  if (number != c->DiskSequence)
    { Pad2LinuxEspSetError(c,Pad2LinuxEspBindingError,"partition number or disk sequence changed",0); return 0; }
  if (!Pad2LinuxEspSysNumber(c,c->PartitionPath,"start",&start) ||
      !Pad2LinuxEspSysNumber(c,c->PartitionPath,"size",&count)) return 0;
  if (Pad2EspMatchLinux512(e,start,count) != Pad2EspIdentityOk)
    { Pad2LinuxEspSetError(c,Pad2LinuxEspBindingError,"kernel/GPT partition geometry mismatch",0); return 0; }
  int readonly = 0, block = 0;
  uint64_t partbytes = 0, diskbytes = 0;
  if (ioctl(c->PartitionFd,BLKROGET,&readonly))
    { Pad2LinuxEspSetError(c,Pad2LinuxEspIoError,"ESP protection query failed",errno); return 0; }
  if (!Pad2LinuxEspSysNumber(c,c->PartitionPath,"ro",&sysro)) return 0;
  if (readonly != c->ExpectedReadOnly || sysro != (uint64_t)c->ExpectedReadOnly)
    { Pad2LinuxEspSetError(c,Pad2LinuxEspProtectionError,c->ExpectedReadOnly ? "ESP block protection absent" : "ESP protection does not match expected unprotected observation",0); return 0; }
  if (ioctl(c->ParentFd,BLKSSZGET,&block) || block != (int)e->BlockBytes ||
      ioctl(c->PartitionFd,BLKSSZGET,&block) || block != (int)e->BlockBytes)
    { Pad2LinuxEspSetError(c,Pad2LinuxEspBindingError,"logical block size changed",0); return 0; }
  if (ioctl(c->PartitionFd,BLKGETSIZE64,&partbytes) || ioctl(c->ParentFd,BLKGETSIZE64,&diskbytes) ||
      partbytes != e->BlockCount*e->BlockBytes || diskbytes != (e->DiskLastBlock+1)*e->BlockBytes)
    { Pad2LinuxEspSetError(c,Pad2LinuxEspBindingError,"device extents changed",0); return 0; }
  return Pad2LinuxEspNoHolders(c,c->PartitionPath) && Pad2LinuxEspNoHolders(c,c->ParentPath);
}
static int Pad2LinuxEspRead(void *opaque, uint64_t lba, size_t bytes, uint8_t *out) {
  PAD2_LINUX_ESP_CONTEXT *c = opaque;
  uint64_t block = c->Expected.BlockBytes, last = c->Expected.DiskLastBlock;
  if (lba > last || bytes%block || bytes/block > last-lba+1 ||
      lba > (uint64_t)INT64_MAX/block || bytes > (uint64_t)INT64_MAX-lba*block) return -1;
  size_t done = 0;
  while (done < bytes) {
    ssize_t n = pread(c->ParentFd,out+done,bytes-done,(off_t)(lba*block+done));
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return -1;
    done += (size_t)n;
  }
  return 0;
}
static int Pad2LinuxEspGpt(PAD2_LINUX_ESP_CONTEXT *c, PAD2_GPT_WORK *work) {
  PAD2_GPT_IO io = {c,c->Expected.BlockBytes,c->Expected.DiskLastBlock,Pad2LinuxEspRead};
  PAD2_GPT g;
  unsigned failure;
  memset(work,0,sizeof(*work));
  if (!Pad2GptReadDetailed(&io,work,&g,&failure)) {
    c->Error.GptCheck = failure;
    { Pad2LinuxEspSetError(c,Pad2LinuxEspGptError,"GPT validation failed",0); return 0; }
  }
  if (Pad2EspMatchIdentity(&io,&g,&c->Expected) != Pad2EspIdentityOk)
    { Pad2LinuxEspSetError(c,Pad2LinuxEspGptError,"expected GPT identity differs",0); return 0; }
  return 1;
}
static int Pad2LinuxEspRevalidate(PAD2_LINUX_ESP_CONTEXT *c) {
  if (c->Failed) return 0; /* Sticky failure: retain ownership only for cleanup. */
  if (!Pad2LinuxEspOwnerMatches(c))
    { Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"native owner process or namespace changed",0); return 0; }
  if (!c->Ready)
    { Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"context is not open",0); return 0; }
  if (!Pad2LinuxEspBinding(c) || !Pad2LinuxEspGpt(c,c->After)) return 0;
  if (memcmp(c->Before,c->After,sizeof(*c->Before)))
    { Pad2LinuxEspSetError(c,Pad2LinuxEspGptError,"GPT changed during observation",0); return 0; }
  return Pad2LinuxEspBinding(c);
}
static int Pad2LinuxEspOpenExpectedProtection(PAD2_LINUX_ESP_CONTEXT *c, const char *partition,
    const char *expected_parent, const PAD2_ESP_IDENTITY *e,
    PAD2_LINUX_ESP_LOCK lock, int partition_claim, int expected_readonly) {
  if (c->OwnsResources || c->Ready || c->Failed || c->RecoveryOnly || c->CleanupSource)
    { Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"context must be initialized and unused",0); return 0; }
  if (!partition || !expected_parent || !e || partition[0] != '/' ||
      strlen(partition) >= PATH_MAX || strlen(expected_parent) >= PATH_MAX ||
      (lock != Pad2LinuxEspSharedObserver && lock != Pad2LinuxEspExclusiveOwner) ||
      (partition_claim != 0 && partition_claim != 1) ||
      (expected_readonly != 0 && expected_readonly != 1) ||
      e->BlockBytes < 512 || e->BlockBytes > 4096 || (e->BlockBytes&(e->BlockBytes-1)) ||
      !e->BlockCount || e->BlockCount > (uint64_t)INT64_MAX/e->BlockBytes ||
      e->DiskLastBlock >= (uint64_t)INT64_MAX/e->BlockBytes)
    { Pad2LinuxEspSetError(c,Pad2LinuxEspInputError,"invalid expected geometry or context input",0); return 0; }
  c->Expected = *e; c->Lock = lock; c->PartitionClaim = partition_claim;
  c->ExpectedReadOnly = expected_readonly;
  c->OwnerPid=getpid();
  if(stat("/proc/thread-self/ns/pid",&c->OwnerPidNamespace) || stat("/proc/thread-self/ns/mnt",&c->OwnerMountNamespace))
    { Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"native owner namespaces unavailable",errno); return 0; }
  if (!realpath(expected_parent,c->ParentPath) || strncmp(c->ParentPath,"/sys/devices/",13) ||
      strcmp(c->ParentPath,expected_parent))
    { Pad2LinuxEspSetError(c,Pad2LinuxEspInputError,"expected parent must be an enrolled canonical sysfs path",0); return 0; }
  strcpy(c->PartitionNode,partition);
  c->OwnsResources = 1;
  c->PartitionFd = open(partition,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|(partition_claim?O_EXCL:0));
  if (c->PartitionFd < 0) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspIoError,
                     partition_claim && errno==EBUSY ? "ESP already claimed or mounted" : "partition open failed",errno);
    goto failed;
  }
  if (fstat(c->PartitionFd,&c->PartitionStat) || !S_ISBLK(c->PartitionStat.st_mode)) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspBindingError,"partition is not a block device",0); goto failed;
  }
  if (!Pad2LinuxEspSysPath(c,c->PartitionStat.st_rdev,c->PartitionPath)) goto failed;
  const char *name = strrchr(c->ParentPath,'/');
  if (!name || !name[1] || strspn(name+1,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.") != strlen(name+1) ||
      snprintf(c->ParentNode,PATH_MAX,"/dev/%s",name+1) >= PATH_MAX) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspInputError,"unsupported parent name",0); goto failed;
  }
  c->ParentFd = open(c->ParentNode,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
  if (c->ParentFd < 0) { Pad2LinuxEspSetError(c,Pad2LinuxEspIoError,"parent open failed",errno); goto failed; }
  if (fstat(c->ParentFd,&c->ParentStat) || !S_ISBLK(c->ParentStat.st_mode)) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspBindingError,"parent is not a block device",0); goto failed;
  }
  if (flock(c->ParentFd,(lock==Pad2LinuxEspExclusiveOwner?LOCK_EX:LOCK_SH)|LOCK_NB) ||
      flock(c->PartitionFd,LOCK_SH|LOCK_NB)) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspLockError,"identity inspection lock unavailable",errno); goto failed;
  }
  if (!Pad2LinuxEspSysNumber(c,c->ParentPath,"diskseq",&c->DiskSequence)) goto failed;
  if (!c->DiskSequence) { Pad2LinuxEspSetError(c,Pad2LinuxEspBindingError,"invalid disk sequence",0); goto failed; }
  c->Before = calloc(1,sizeof(*c->Before)); c->After = calloc(1,sizeof(*c->After));
  if (!c->Before || !c->After) { Pad2LinuxEspSetError(c,Pad2LinuxEspIoError,"GPT work allocation failed",ENOMEM); goto failed; }
  if (!Pad2LinuxEspBinding(c) || !Pad2LinuxEspGpt(c,c->Before)) goto failed;
  c->Ready = 1;
  if (!Pad2LinuxEspRevalidate(c)) goto failed;
  return 1;
failed:
  Pad2LinuxEspClose(c);
  return 0;
}
/* Default observer/health callers retain the required-protection contract. */
static int Pad2LinuxEspOpen(PAD2_LINUX_ESP_CONTEXT *c, const char *partition,
    const char *expected_parent, const PAD2_ESP_IDENTITY *e,
    PAD2_LINUX_ESP_LOCK lock, int partition_claim) {
  return Pad2LinuxEspOpenExpectedProtection(c,partition,expected_parent,e,lock,partition_claim,1);
}

/* A fresh open file description is necessary: dup() would retain the old
 * O_EXCL block claim. Keep the parent BSD owner throughout the transition. */
/* Internal modes: 0 ordinary owner; 1 cleanup acquire; 2 health-gated cleanup
 * release. Mode 2's caller must run protected unmounted health immediately
 * before this transition. Public ordinary callers cannot select these modes. */
static int Pad2LinuxEspChangePartitionClaim(PAD2_LINUX_ESP_CONTEXT *c, int claim, int cleanup_mode) {
  if (c->Failed) return 0;
  if (!c->Ready || c->ExpectedReadOnly != 1 || c->Lock != Pad2LinuxEspExclusiveOwner ||
      (claim != 0 && claim != 1) || cleanup_mode<0 || cleanup_mode>2 ||
      (c->CleanupSource && !c->RecoveryOnly) ||
      (!cleanup_mode && c->RecoveryOnly) ||
      (cleanup_mode && !c->RecoveryOnly) ||
      (cleanup_mode==1 && claim!=1) || (cleanup_mode==2 && claim!=0)) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspStateError,"claim transition requires the retained exclusive owner",0);
    return 0;
  }
  if (!Pad2LinuxEspRevalidate(c)) return 0;
  if (claim == c->PartitionClaim) return 1;
  int fresh = open(c->PartitionNode,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|(claim?O_EXCL:0));
  if (fresh < 0) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspLockError,"partition claim transition open failed",errno);
    return 0;
  }
  if (!Pad2LinuxEspNodeSame(c,c->PartitionNode,fresh,&c->PartitionStat)) { close(fresh); return 0; }
  if (flock(fresh,LOCK_SH|LOCK_NB)) {
    int saved=errno; close(fresh);
    Pad2LinuxEspSetError(c,Pad2LinuxEspLockError,"partition claim transition lock failed",saved);
    return 0;
  }
  if (!Pad2LinuxEspRevalidate(c)) { close(fresh); return 0; }
  int previous=c->PartitionFd;
  c->PartitionFd=fresh;
  c->PartitionClaim=claim;
  if (close(previous)<0) {
    Pad2LinuxEspSetError(c,Pad2LinuxEspIoError,"previous partition descriptor close failed",errno);
    return 0;
  }
  return Pad2LinuxEspRevalidate(c);
}
static int Pad2LinuxEspSetPartitionClaim(PAD2_LINUX_ESP_CONTEXT *c, int claim) {
  return Pad2LinuxEspChangePartitionClaim(c,claim,0);
}

#endif

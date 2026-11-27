/* Linux-side managed snapshot tool. Firmware remains read-only.
 * Slots must already be separate regular 64 KiB files. Initial provisioning and
 * ESP identity/mount protection belong to the guarded caller. No device opens.
 */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#define _DEFAULT_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include "Pad2BootImport.h"
#include "Pad2BootStoreIo.h"
#include "Pad2BootAppend.h"
#include "Pad2BootDefault.h"
#include "Pad2BootRemove.h"
static uint8_t work[3][PAD2_STORE_SLOT_BYTES],input[PAD2_STORE_SLOT_BYTES];
static uint8_t appended[PAD2_STORE_BODY_BYTES];
typedef struct { int fd[2]; } FILES;
static void printJsonUtf16(const uint8_t *p,size_t bytes){
  for(size_t c=0;c+1<bytes;c+=2){
    unsigned u=Pad2Lo16(p+c);if(!u)break;
    if(u>=0x20&&u<0x7f&&u!='"'&&u!='\\')putchar((int)u);else printf("\\u%04x",u);
  }
}
static void printEfiPath(const uint8_t *option,size_t bytes){
  PAD2_LOAD_OPTION_VIEW v;
  if(!Pad2LoadOptionView(option,bytes,&v))return;
  const uint8_t *p=option+v.FilePathOffset;
  for(size_t at=0;at+4<=v.FilePathBytes;){
    unsigned type=p[at],sub=p[at+1],len=Pad2Lo16(p+at+2);
    if(len<4||len>v.FilePathBytes-at)break;
    if(type==4&&sub==4&&len>=6){
      printf(",\"path\":\"");printJsonUtf16(p+at+4,len-4);printf("\"");return;
    }
    if(type==0x7f)break;
    at+=len;
  }
}
static int transfer(void *ctx,unsigned slot,size_t offset,uint8_t *p,size_t n,int writing) {
  FILES *f=ctx;if(slot>1 || offset>PAD2_STORE_SLOT_BYTES || n>PAD2_STORE_SLOT_BYTES-offset)return -1;
  while(n){
    ssize_t got=writing?pwrite(f->fd[slot],p,n,(off_t)offset):pread(f->fd[slot],p,n,(off_t)offset);
    if(got<0 && errno==EINTR)continue;
    if(got<=0 || (size_t)got>n)return -1;
    p+=got;offset+=(size_t)got;n-=(size_t)got;
  }
  return 0;
}
static int readSlot(void *c,unsigned s,size_t o,uint8_t *p,size_t n){return transfer(c,s,o,p,n,0);}
static int writeSlot(void *c,unsigned s,size_t o,const uint8_t *p,size_t n){return transfer(c,s,o,(uint8_t *)p,n,1);}
static int flushSlots(void *c){FILES *f=c;return fsync(f->fd[0]) || fsync(f->fd[1]);}
static int openSlot(const char *path,int write,struct stat *st){
  int fd=open(path,(write?O_RDWR:O_RDONLY)|O_NOFOLLOW|O_CLOEXEC);
  if(fd<0)return -1;
  if(fstat(fd,st) || !S_ISREG(st->st_mode) || st->st_size!=PAD2_STORE_SLOT_BYTES || st->st_nlink!=1){close(fd);return -1;}
  return fd;
}
int main(int argc,char **argv){
  int committing=argc>=2 && !strcmp(argv[1],"--commit");
  int appending=argc>=2 && !strcmp(argv[1],"--append");
  int defaulting=argc==5 && !strcmp(argv[1],"--default");
  int removing=argc==5 && !strcmp(argv[1],"--remove");
  int listing=argc==4 && !strcmp(argv[1],"--list");
  unsigned appendedNumber=0,alreadyPresent=0;
  int initializing=argc==6 && !strcmp(argv[5],"--initialize");
  int writing=committing||appending||defaulting||removing;
  if(!((argc==4 && !strcmp(argv[1],"--inspect")) || (committing && (argc==5 || initializing)) || (appending && argc==5) || defaulting || removing || listing)){
    fprintf(stderr,"Usage: --inspect SLOT0 SLOT1 | --list SLOT0 SLOT1 | --commit SLOT0 SLOT1 INPUT [--initialize] | --append SLOT0 SLOT1 EFI_LOAD_OPTION | --default SLOT0 SLOT1 NUMBER | --remove SLOT0 SLOT1 NUMBER\n");return 2;}
  FILES f={{-1,-1}};struct stat a,b;int result=1;
  f.fd[0]=openSlot(argv[2],writing,&a);f.fd[1]=openSlot(argv[3],writing,&b);
  if(f.fd[0]<0 || f.fd[1]<0 || (a.st_dev==b.st_dev && a.st_ino==b.st_ino))goto done;
  /* Every cooperating writer locks the first slot before touching either. */
  if(flock(f.fd[0],(writing?LOCK_EX:LOCK_SH)|LOCK_NB))goto done;
  if(appending){
    struct stat st;int in=open(argv[4],O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(in<0)goto done;
    if(fstat(in,&st)||!S_ISREG(st.st_mode)||st.st_nlink!=1||st.st_size<8||st.st_size>(off_t)(PAD2_STORE_BODY_BYTES-32)){close(in);goto done;}
    size_t bytes=(size_t)st.st_size;
    FILES source={{in,in}};
    int failed=readSlot(&source,0,0,input,bytes);
    close(in);
    if(failed)goto done;
    if(readSlot(&f,0,0,work[0],PAD2_STORE_SLOT_BYTES)||readSlot(&f,1,0,work[1],PAD2_STORE_SLOT_BYTES))goto done;
    PAD2_BOOT_IMPORT current;const enum Pad2ImportRead reads[2]={Pad2ImportReadOk,Pad2ImportReadOk};
    if(Pad2BootImportReadOnly(work,reads,&current)!=Pad2ImportOk||!current.Count)goto done;
    PAD2_STORE_RECORD record;if(!Pad2BootStoreRecord(work[current.Slot],PAD2_STORE_SLOT_BYTES,&record))goto done;
    size_t n=0;uint16_t number=0;
    enum Pad2AppendStatus status=Pad2BootAppend(record.Payload,record.PayloadBytes,input,bytes,appended,sizeof(appended),&n,&number);
    if(status!=Pad2AppendOk&&status!=Pad2AppendPresent)goto done;
    appendedNumber=number;alreadyPresent=status==Pad2AppendPresent;
    if(!alreadyPresent){PAD2_STORE_IO io={&f,readSlot,writeSlot,flushSlots};
      if(Pad2BootStoreCommit(&io,appended,n,0,work)!=Pad2StoreOk)goto done;}
  }
  if(defaulting){
    char *end=NULL;errno=0;unsigned long wanted=strtoul(argv[4],&end,10);
    if(errno||!end||*end||end==argv[4]||wanted>65535)goto done;
    if(readSlot(&f,0,0,work[0],PAD2_STORE_SLOT_BYTES)||readSlot(&f,1,0,work[1],PAD2_STORE_SLOT_BYTES))goto done;
    PAD2_BOOT_IMPORT current;const enum Pad2ImportRead reads[2]={Pad2ImportReadOk,Pad2ImportReadOk};
    if(Pad2BootImportReadOnly(work,reads,&current)!=Pad2ImportOk||!current.Count)goto done;
    PAD2_STORE_RECORD record;if(!Pad2BootStoreRecord(work[current.Slot],PAD2_STORE_SLOT_BYTES,&record))goto done;
    size_t n=0;enum Pad2DefaultStatus status=Pad2BootSetDefault(record.Payload,record.PayloadBytes,(uint16_t)wanted,appended,sizeof(appended),&n);
    if(status==Pad2DefaultOk){PAD2_STORE_IO io={&f,readSlot,writeSlot,flushSlots};
      if(Pad2BootStoreCommit(&io,appended,n,0,work)!=Pad2StoreOk)goto done;}
    else if(status!=Pad2DefaultAlready){fprintf(stderr,"Default refused: %u\n",(unsigned)status);goto done;}
  }
  if(removing){
    char *end=NULL;errno=0;unsigned long wanted=strtoul(argv[4],&end,10);
    if(errno||!end||*end||end==argv[4]||argv[4][0]=='-'||wanted>65535)goto done;
    if(readSlot(&f,0,0,work[0],PAD2_STORE_SLOT_BYTES)||readSlot(&f,1,0,work[1],PAD2_STORE_SLOT_BYTES))goto done;
    PAD2_BOOT_IMPORT current;const enum Pad2ImportRead reads[2]={Pad2ImportReadOk,Pad2ImportReadOk};
    if(Pad2BootImportReadOnly(work,reads,&current)!=Pad2ImportOk||!current.Count)goto done;
    PAD2_STORE_RECORD record;if(!Pad2BootStoreRecord(work[current.Slot],PAD2_STORE_SLOT_BYTES,&record))goto done;
    size_t n=0;enum Pad2RemoveStatus status=Pad2BootRemove(record.Payload,record.PayloadBytes,(uint16_t)wanted,appended,sizeof(appended),&n);
    if(status==Pad2RemoveOk){PAD2_STORE_IO io={&f,readSlot,writeSlot,flushSlots};
      if(Pad2BootStoreCommit(&io,appended,n,0,work)!=Pad2StoreOk)goto done;}
    else{fprintf(stderr,"Remove refused: %u\n",(unsigned)status);goto done;}
  }
  if(committing){
    struct stat st;int in=openSlot(argv[4],0,&st);if(in<0)goto done;
    FILES source={{in,in}};int failed=readSlot(&source,0,0,input,sizeof(input));close(in);
    PAD2_STORE_RECORD record;PAD2_BOOT_REGISTRY registry;
    if(failed || !Pad2BootStoreRecord(input,sizeof(input),&record) ||
       !Pad2BootRegistryParse(record.Payload,record.PayloadBytes,&registry) || registry.HasNext ||
       (registry.HasTimeout && registry.Timeout>60))goto done;
    PAD2_STORE_IO io={&f,readSlot,writeSlot,flushSlots};
    enum Pad2StoreStatus status=Pad2BootStoreCommit(&io,record.Payload,record.PayloadBytes,initializing,work);
    if(status!=Pad2StoreOk){fprintf(stderr,"Commit failed: %u\n",(unsigned)status);goto done;}
  }
  if(readSlot(&f,0,0,work[0],PAD2_STORE_SLOT_BYTES) || readSlot(&f,1,0,work[1],PAD2_STORE_SLOT_BYTES))goto done;
  PAD2_BOOT_IMPORT imported;const enum Pad2ImportRead reads[2]={Pad2ImportReadOk,Pad2ImportReadOk};
  if(Pad2BootImportReadOnly(work,reads,&imported)!=Pad2ImportOk)goto done;
  printf("{\"slot\":%u,\"generation\":%llu,\"timeout\":%u,\"order\":[",imported.Slot,(unsigned long long)imported.Generation,imported.Registry.HasTimeout?imported.Registry.Timeout:5);
  for(unsigned i=0;i<imported.Count;++i)printf("%s%u",i?",":"",imported.Registry.Number[imported.Sequence[i]]);
  printf("]");
  if(listing||defaulting||removing){printf(",\"entries\":[");
  for(unsigned i=0;i<imported.Count;++i){
    unsigned k=imported.Sequence[i];const uint8_t *o=imported.Registry.Option[k];size_t ob=imported.Registry.OptionBytes[k];
    const char *kind=Pad2BootKind(o,ob);
    PAD2_LOAD_OPTION_VIEW v;printf("%s{\"number\":%u,\"kind\":\"%s\",\"label\":\"",i?",":"",imported.Registry.Number[k],kind);
    if(Pad2LoadOptionView(o,ob,&v))printJsonUtf16(o+v.DescriptionOffset,v.DescriptionBytes);
    printf("\"");
    if(!strcmp(kind,"efi"))printEfiPath(o,ob);
    printf("}");}
  printf("]");}
  if(appending)printf(",\"appended_number\":%u,\"already_present\":%s",appendedNumber,alreadyPresent?"true":"false");
  puts("}");
  result=0;
 done:
  if(f.fd[0]>=0)close(f.fd[0]);
  if(f.fd[1]>=0)close(f.fd[1]);
  if(result)fprintf(stderr,"STOP: snapshot operation refused or failed.\n");
  return result;
}

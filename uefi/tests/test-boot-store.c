/* Test the same bounded C codecs intended for a future firmware adapter. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "Pad2BootSelection.h"
#include "Pad2BootStoreIo.h"
#include "Pad2BootImport.h"

static uint8_t oldSlot[PAD2_STORE_SLOT_BYTES],newSlot[PAD2_STORE_SLOT_BYTES];
static uint8_t trial[PAD2_STORE_SLOT_BYTES],randomData[PAD2_STORE_SLOT_BYTES];
static uint8_t work[3][PAD2_STORE_SLOT_BYTES];
typedef struct {
  uint8_t Cache[2][PAD2_STORE_SLOT_BYTES],Durable[2][PAD2_STORE_SLOT_BYTES];
  unsigned Call,FailAt,Writes,Partial,CorruptRead;
} TEST_IO;
static TEST_IO device;
static int readIo(void *context,unsigned slot,size_t offset,uint8_t *p,size_t n) {
  TEST_IO *d=context; assert(slot<2 && offset+n<=PAD2_STORE_SLOT_BYTES);
  if (++d->Call==d->FailAt) return -1;
  memcpy(p,d->Cache[slot]+offset,n);
  if (d->CorruptRead && d->Call==9) p[0]^=1;
  return 0;
}
static int writeIo(void *context,unsigned slot,size_t offset,const uint8_t *p,size_t n) {
  TEST_IO *d=context; assert(slot<2 && offset+n<=PAD2_STORE_SLOT_BYTES);
  ++d->Writes;
  if (++d->Call==d->FailAt) {
    if (d->Partial) {
      memcpy(d->Cache[slot]+offset,p,n/2);
      memcpy(d->Durable[slot]+offset,p,n/2);
    }
    return -1;
  }
  memcpy(d->Cache[slot]+offset,p,n); return 0;
}
static int flushIo(void *context) {
  TEST_IO *d=context;
  if (++d->Call==d->FailAt) {
    /* A reported flush failure may still have persisted the whole write. */
    if (d->Partial) memcpy(d->Durable,d->Cache,sizeof(d->Cache));
    return -1;
  }
  memcpy(d->Durable,d->Cache,sizeof(d->Cache)); return 0;
}
static FILE *openFile(const char *directory,const char *name) {
  char path[4096]; int n=snprintf(path,sizeof(path),"%s/%s",directory,name);
  assert(n>0 && (size_t)n<sizeof(path)); FILE *f=fopen(path,"rb"); assert(f); return f;
}
static void readSlot(const char *directory,const char *name,uint8_t *buffer) {
  FILE *f=openFile(directory,name);
  assert(fread(buffer,1,PAD2_STORE_SLOT_BYTES,f)==PAD2_STORE_SLOT_BYTES);
  assert(fgetc(f)==EOF && !ferror(f) && fclose(f)==0);
}
int main(int argc,char **argv) {
  assert(argc==2);
  readSlot(argv[1],"old.bin",oldSlot); readSlot(argv[1],"new.bin",newSlot);
  {
    PAD2_BOOT_IMPORT imported;
    enum Pad2ImportRead reads[2]={Pad2ImportReadMissing,Pad2ImportReadMissing};
    memset(work,0,sizeof(work));
    assert(Pad2BootImportReadOnly(work,reads,&imported)==Pad2ImportAbsent);
    memcpy(work[0],oldSlot,sizeof(oldSlot));reads[0]=Pad2ImportReadOk;
    assert(Pad2BootImportReadOnly(work,reads,&imported)==Pad2ImportOk);
    assert(imported.Slot==0 && imported.Generation==3 && imported.Count==2);
    assert(imported.Registry.HasTimeout && imported.Registry.Timeout==5);
    reads[1]=Pad2ImportReadError;
    assert(Pad2BootImportReadOnly(work,reads,&imported)==Pad2ImportIoError);
    assert(imported.Count==0 && imported.Registry.Count==0);
    reads[1]=Pad2ImportReadOk;memcpy(work[1],newSlot,sizeof(newSlot));
    assert(Pad2BootImportReadOnly(work,reads,&imported)==Pad2ImportNeedsWritableBootNext);
    assert(imported.Count==0);
    work[1][0]^=1; /* Recover the previous valid snapshot after a torn new one. */
    assert(Pad2BootImportReadOnly(work,reads,&imported)==Pad2ImportOk);
    assert(imported.Generation==3);
    work[0][0]^=1;
    assert(Pad2BootImportReadOnly(work,reads,&imported)==Pad2ImportCorrupt);
    assert(imported.Count==0);
    reads[1]=Pad2ImportReadMissing; /* A failed adapter must not leave old bytes. */
    assert(Pad2BootImportReadOnly(work,reads,&imported)==Pad2ImportInvalid);
  }
  FILE *f=openFile(argv[1],"cases.bin"); uint8_t expected[4]; unsigned cases=0;
  while (fread(expected,1,4,f)==4) {
    assert(fread(trial,1,sizeof(trial),f)==sizeof(trial));
    int choice=Pad2BootStoreChoose(oldSlot,trial);
    if (choice!=(int32_t)Pad2Lo32(expected)) {
      fprintf(stderr,"selection case %u: got %d expected %d\n",cases,choice,(int32_t)Pad2Lo32(expected));
      return 1;
    }
    ++cases;
  }
  assert(!ferror(f) && fclose(f)==0);
  PAD2_STORE_RECORD record;
  assert(Pad2BootStoreRecord(newSlot,sizeof(newSlot),&record));
  PAD2_BOOT_REGISTRY registry;
  assert(Pad2BootRegistryParse(record.Payload,record.PayloadBytes,&registry));
  assert(registry.Count==2 && registry.HasNext && registry.Next==9);
  assert(registry.HasTimeout && registry.Timeout==5 && registry.OrderCount==2);
  unsigned sequence[PAD2_STORE_MAX_OPTIONS];
  assert(Pad2BootSequence(&registry,0,sequence)==-1);
  assert(Pad2BootSequence(&registry,1,sequence)==2);
  assert(registry.Number[sequence[0]]==9 && registry.Number[sequence[1]]==7);
  size_t withoutNext=0;
  assert(Pad2BootRemoveNext(record.Payload,record.PayloadBytes,trial,sizeof(trial),&withoutNext));
  PAD2_BOOT_REGISTRY consumed;
  assert(Pad2BootRegistryParse(trial,withoutNext,&consumed) && !consumed.HasNext);
  assert(Pad2BootSequence(&consumed,0,sequence)==2 && consumed.Number[sequence[0]]==7);
  registry.Next=0xffff; /* Missing BootNext is still consumed before fallback. */
  assert(Pad2BootSequence(&registry,0,sequence)==-1);
  assert(Pad2BootSequence(&registry,1,sequence)==2 && registry.Number[sequence[0]]==7);
  registry.Next=7;
  uint8_t inactive[4096]; assert(registry.OptionBytes[0]<sizeof(inactive));
  memcpy(inactive,registry.Option[0],registry.OptionBytes[0]); inactive[0]=0;
  registry.Option[0]=inactive;
  assert(Pad2BootSequence(&registry,1,sequence)==2 && sequence[0]==0);
  registry.HasNext=0;
  assert(Pad2BootSequence(&registry,0,sequence)==1 && sequence[0]==1);
  PAD2_LOAD_OPTION_VIEW option;
  assert(Pad2LoadOptionView(registry.Option[0],registry.OptionBytes[0],&option));
  assert(!Pad2LoadOptionAutoBoot(&option)); option.Attributes=0x101;
  assert(!Pad2LoadOptionAutoBoot(&option)); option.Attributes=9;
  assert(Pad2LoadOptionAutoBoot(&option));

  /* Exercise the actual transaction writer and failed durability/readback. */
  PAD2_STORE_IO io={&device,readIo,writeIo,flushIo};
  unsigned ioCases=0;
  for (unsigned fail=0;fail<=9;++fail) for (unsigned partial=0;partial<2;++partial) {
    memset(&device,0,sizeof(device));
    memcpy(device.Cache[0],oldSlot,sizeof(oldSlot));
    memcpy(device.Cache[1],oldSlot,sizeof(oldSlot));
    memcpy(device.Durable,device.Cache,sizeof(device.Cache));
    device.FailAt=fail; device.Partial=partial;
    enum Pad2StoreStatus status=Pad2BootStoreCommit(&io,record.Payload,record.PayloadBytes,0,work);
    assert((status==Pad2StoreOk)==(fail==0));
    int selected=Pad2BootStoreChoose(device.Durable[0],device.Durable[1]);
    assert(selected>=0);
    assert(!memcmp(device.Durable[selected],oldSlot,sizeof(oldSlot)) ||
           !memcmp(device.Durable[selected],newSlot,sizeof(newSlot)));
    assert(!memcmp(device.Durable[0],oldSlot,sizeof(oldSlot)));
    ++ioCases;
  }
  memset(&device,0,sizeof(device));
  assert(Pad2BootStoreCommit(&io,record.Payload,record.PayloadBytes,0,work)==Pad2StoreUninitialized);
  assert(!device.Writes);
  assert(Pad2BootStoreCommit(&io,record.Payload,record.PayloadBytes,1,work)==Pad2StoreOk);
  memset(&device,0,sizeof(device)); device.CorruptRead=1;
  memcpy(device.Cache[0],oldSlot,sizeof(oldSlot));
  assert(Pad2BootStoreCommit(&io,record.Payload,record.PayloadBytes,0,work)==Pad2StoreVerifyError);
  memset(&device,0,sizeof(device));
  assert(Pad2BootStoreEncode(device.Cache[0],record.Payload,record.PayloadBytes,UINT64_MAX));
  assert(Pad2BootStoreCommit(&io,record.Payload,record.PayloadBytes,0,work)==Pad2StoreGenerationExhausted);
  assert(!device.Writes);

  /* Power loss model: other slot untouched; footer invalidation durable before
   * body rewrite; body durable before commit. Test every byte boundary through
   * populated data and commit header, plus sector boundaries through padding.
   * An old target record is tested, not just initially zero media.
   */
  unsigned cuts=0;
  for (size_t cut=0;cut<=PAD2_STORE_SLOT_BYTES-PAD2_STORE_BODY_BYTES;++cut) {
    if (cut>32 && cut%512) continue;
    memcpy(trial,oldSlot,sizeof(trial));
    memset(trial+PAD2_STORE_BODY_BYTES,0,cut);
    assert(Pad2BootStoreChoose(newSlot,trial)==0); ++cuts;
  }
  for (size_t cut=0;cut<=PAD2_STORE_BODY_BYTES;++cut) {
    if (cut>32+record.PayloadBytes && cut%512) continue;
    memcpy(trial,oldSlot,sizeof(trial));
    memset(trial+PAD2_STORE_BODY_BYTES,0,PAD2_STORE_SLOT_BYTES-PAD2_STORE_BODY_BYTES);
    memcpy(trial,newSlot,cut);
    assert(Pad2BootStoreChoose(oldSlot,trial)==0); ++cuts;
  }
  for (size_t cut=0;cut<=PAD2_STORE_SLOT_BYTES-PAD2_STORE_BODY_BYTES;++cut) {
    if (cut>32 && cut%512) continue;
    memcpy(trial,newSlot,PAD2_STORE_BODY_BYTES);
    memset(trial+PAD2_STORE_BODY_BYTES,0,PAD2_STORE_SLOT_BYTES-PAD2_STORE_BODY_BYTES);
    memcpy(trial+PAD2_STORE_BODY_BYTES,newSlot+PAD2_STORE_BODY_BYTES,cut);
    int choice=Pad2BootStoreChoose(oldSlot,trial);
    assert(choice==0 || choice==1);
    if (choice==1) assert(!memcmp(trial,newSlot,sizeof(trial)));
    ++cuts;
  }
  /* Deterministic malformed bytes, with all lengths confined to mapped buffers. */
  uint32_t rng=0x50414432;
  for (unsigned i=0;i<10000;++i) {
    size_t len=i%sizeof(randomData);
    for (size_t j=0;j<len;++j) {
      rng^=rng<<13; rng^=rng>>17; rng^=rng<<5; randomData[j]=(uint8_t)rng;
    }
    (void)Pad2LoadOptionView(randomData,len,&option);
    (void)Pad2BootRegistryParse(randomData,len,&registry);
  }
  printf("PASS: %u independently encoded registry/record cases, %u transaction failure cases, initialization/readback/wrap guards, BootNext selection/consumption, %u modeled power-cut boundaries, 10000 malformed inputs; ASan/UBSan\n",cases,ioCases,cuts);
  return 0;
}

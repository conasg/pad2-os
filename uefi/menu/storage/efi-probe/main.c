/* Runs only in an isolated VM with an explicit PAD2PROB identity file.
 * Prototype managed entries on that VM disk; not a tablet boot application.
 */
#include <Uefi.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/DevicePath.h>
#include <Guid/GlobalVariable.h>
#define PAD2_EFI_BUILD 1
#include "../Pad2BootSelection.h"
#include "../Pad2BootStoreIo.h"
#include "discovery.h"

static EFI_SYSTEM_TABLE *System;
static EFI_FILE_PROTOCOL *Root,*Files[2];
static uint8_t Work[3][PAD2_STORE_SLOT_BYTES],Payload[4096],Consumed[4096];
static uint8_t Path[4096];

static void say(CHAR16 *message) {System->ConOut->OutputString(System->ConOut,message);}
static EFI_STATUS openFile(CHAR16 *name,UINT64 mode,EFI_FILE_PROTOCOL **file) {
  return Root->Open(Root,file,name,mode,0);
}
static int readSlot(void *unused,unsigned slot,size_t offset,uint8_t *p,size_t n) {
  (void)unused; if (!sameMedia() || slot>1 || offset>PAD2_STORE_SLOT_BYTES || n>PAD2_STORE_SLOT_BYTES-offset) return -1;
  UINTN size=n; EFI_STATUS s=Files[slot]->SetPosition(Files[slot],offset);
  if (!EFI_ERROR(s)) s=Files[slot]->Read(Files[slot],&size,p);
  return EFI_ERROR(s) || size!=n || !sameMedia();
}
static int writeSlot(void *unused,unsigned slot,size_t offset,const uint8_t *p,size_t n) {
  (void)unused; if (!sameMedia() || slot>1 || offset>PAD2_STORE_SLOT_BYTES || n>PAD2_STORE_SLOT_BYTES-offset) return -1;
  UINTN size=n; EFI_STATUS s=Files[slot]->SetPosition(Files[slot],offset);
  if (!EFI_ERROR(s)) s=Files[slot]->Write(Files[slot],&size,(VOID *)p);
  return EFI_ERROR(s) || size!=n || !sameMedia();
}
static int flushSlots(void *unused) {
  (void)unused;
  return !sameMedia() || EFI_ERROR(Files[0]->Flush(Files[0])) || EFI_ERROR(Files[1]->Flush(Files[1])) || !sameMedia();
}

EFI_STATUS EFIAPI EfiMain(EFI_HANDLE image,EFI_SYSTEM_TABLE *system) {
  System=system; EFI_BOOT_SERVICES *bs=system->BootServices;
  EFI_GUID loadedGuid=EFI_LOADED_IMAGE_PROTOCOL_GUID;
  EFI_GUID fsGuid=EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
  EFI_GUID globalGuid=EFI_GLOBAL_VARIABLE;
  EFI_LOADED_IMAGE_PROTOCOL *loaded=NULL; EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs=NULL;
  EFI_FILE_PROTOCOL *file=NULL;
  EFI_STATUS status; UINTN bytes; int selected;
  PAD2_STORE_IO io={NULL,readSlot,writeSlot,flushSlots};
  PAD2_STORE_RECORD record; PAD2_BOOT_REGISTRY registry;
  say(L"PAD2 OFFLINE EFI PROBE START\r\n");
#define REQUIRE(C,M) do {if (!(C)) {say(L"PAD2 FAIL: " M L"\r\n"); goto fail;}} while(0)
  status=bs->HandleProtocol(image,&loadedGuid,(VOID **)&loaded);
  REQUIRE(!EFI_ERROR(status) && loaded,L"loaded image");
  status=bs->HandleProtocol(loaded->DeviceHandle,&fsGuid,(VOID **)&fs);
  REQUIRE(!EFI_ERROR(status) && fs,L"filesystem");
  REQUIRE(!EFI_ERROR(fs->OpenVolume(fs,&Root)),L"open root");
  REQUIRE(!EFI_ERROR(openFile(L"\\EFI\\PAD2\\IDENTITY.BIN",EFI_FILE_MODE_READ,&file)),L"VM identity file");
  uint8_t identity[9]; bytes=sizeof(identity);
  status=file->Read(file,&bytes,identity); file->Close(file);
  REQUIRE(!EFI_ERROR(status) && bytes==8 && !memcmp(identity,"PAD2PROB",8),L"VM identity mismatch");
  REQUIRE(discover(bs,loaded->DeviceHandle),L"GPT disk/ESP identity and media");
  say(L"PAD2 GPT IDENTITY PASS\r\n");
  /* Optional copied-driver PE loader check. Deliberately NEVER StartImage it. */
  if(!EFI_ERROR(openFile(L"\\EFI\\PAD2\\UFSDXE.EFI",EFI_FILE_MODE_READ,&file))) {
    VOID *buffer=NULL;EFI_HANDLE driver=NULL;
    REQUIRE(!EFI_ERROR(bs->AllocatePool(EfiBootServicesData,262144,&buffer)),L"driver buffer");
    bytes=262144;status=file->Read(file,&bytes,buffer);file->Close(file);
    REQUIRE(!EFI_ERROR(status) && bytes<262144,L"read copied driver");
    status=bs->LoadImage(FALSE,image,NULL,buffer,bytes,&driver);bs->FreePool(buffer);
    REQUIRE(!EFI_ERROR(status) && driver,L"copied driver PE load/relocate");
    REQUIRE(!EFI_ERROR(bs->UnloadImage(driver)),L"unload unstarted copied driver");
    say(L"PAD2 COPIED DRIVER LOAD/UNLOAD PASS; NOT STARTED\r\n");
  }
  REQUIRE(!EFI_ERROR(openFile(L"\\EFI\\PAD2\\STORE0.BIN",3,&Files[0])),L"store 0");
  REQUIRE(!EFI_ERROR(openFile(L"\\EFI\\PAD2\\STORE1.BIN",3,&Files[1])),L"store 1");
  REQUIRE(!readSlot(NULL,0,0,Work[0],PAD2_STORE_SLOT_BYTES) &&
          !readSlot(NULL,1,0,Work[1],PAD2_STORE_SLOT_BYTES),L"read stores");
  selected=Pad2BootStoreChoose(Work[0],Work[1]);
  if (selected==-1) {
    REQUIRE(Pad2BsZero(Work[0],PAD2_STORE_SLOT_BYTES) && Pad2BsZero(Work[1],PAD2_STORE_SLOT_BYTES),L"nonblank corrupt store");
    REQUIRE(!EFI_ERROR(openFile(L"\\EFI\\PAD2\\REGISTER.BIN",EFI_FILE_MODE_READ,&file)),L"registration fixture");
    bytes=sizeof(Payload); status=file->Read(file,&bytes,Payload); file->Close(file);
    REQUIRE(!EFI_ERROR(status),L"read registration");
    REQUIRE(Pad2BootRegistryParse(Payload,bytes,&registry) && registry.HasNext,L"initial registry");
    REQUIRE(Pad2BootStoreCommit(&io,Payload,bytes,1,Work)==Pad2StoreOk,L"initial commit");
    say(L"PAD2 INITIAL COMMIT PASS\r\n");
  } else {
    REQUIRE(selected>=0,L"conflicting generations");
    REQUIRE(Pad2BootStoreRecord(Work[selected],PAD2_STORE_SLOT_BYTES,&record),L"record");
    REQUIRE(record.PayloadBytes<=sizeof(Payload),L"payload size");
    bytes=record.PayloadBytes; memcpy(Payload,record.Payload,bytes);
    REQUIRE(Pad2BootRegistryParse(Payload,bytes,&registry),L"persisted registry");
    REQUIRE(record.Generation==2 && !registry.HasNext,L"BootNext persisted deletion");
    say(L"PAD2 RESTART PERSISTENCE PASS\r\n");
  }
  if (registry.HasNext) {
    size_t consumedBytes=0;
    REQUIRE(Pad2BootRemoveNext(Payload,bytes,Consumed,sizeof(Consumed),&consumedBytes),L"remove BootNext");
    REQUIRE(Pad2BootStoreCommit(&io,Consumed,consumedBytes,0,Work)==Pad2StoreOk,L"consume BootNext commit");
    say(L"PAD2 BOOTNEXT DURABLY CONSUMED\r\n");
  }
  unsigned indexes[PAD2_STORE_MAX_OPTIONS];
  int count=Pad2BootSequence(&registry,1,indexes);
  REQUIRE(count==2,L"two harmless test entries");
  unsigned launched=0,missing=0;
  for(int attempt=0;attempt<count;++attempt) {
    unsigned index=indexes[attempt];PAD2_LOAD_OPTION_VIEW option;
    const uint8_t *entry=registry.Option[index];
    REQUIRE(Pad2LoadOptionView(entry,registry.OptionBytes[index],&option),L"load option");
    if(!resolve(bs,entry+option.FilePathOffset,option.FilePathBytes,Path,sizeof(Path))) {
      ++missing;say(L"PAD2 ENTRY RESOLUTION FAILED; NEXT ENTRY\r\n");continue;
    }
    EFI_HANDLE child=NULL;
    status=bs->LoadImage(TRUE,image,(EFI_DEVICE_PATH_PROTOCOL *)Path,NULL,0,&child);
    if(EFI_ERROR(status)) {
      if(child)bs->UnloadImage(child);
      ++missing;say(L"PAD2 LOAD FAILED; NEXT ENTRY\r\n");continue;
    }
    EFI_LOADED_IMAGE_PROTOCOL *childInfo=NULL;
    status=bs->HandleProtocol(child,&loadedGuid,(VOID **)&childInfo);
    if(EFI_ERROR(status) || !childInfo) {bs->UnloadImage(child);continue;}
    childInfo->LoadOptions=(VOID *)(entry+option.OptionalOffset);
    childInfo->LoadOptionsSize=(UINT32)option.OptionalBytes;
    UINT16 current=registry.Number[index];
    status=system->RuntimeServices->SetVariable(L"BootCurrent",&globalGuid,
      EFI_VARIABLE_BOOTSERVICE_ACCESS|EFI_VARIABLE_RUNTIME_ACCESS,sizeof(current),&current);
    if(EFI_ERROR(status)) {bs->UnloadImage(child);continue;}
    status=bs->StartImage(child,NULL,NULL);
    EFI_STATUS cleared=system->RuntimeServices->SetVariable(L"BootCurrent",&globalGuid,0,0,NULL);
    /* Returning EFI applications are normally unloaded by StartImage itself;
     * UnloadImage also covers a loader that returned before starting. */
    bs->UnloadImage(child);
    REQUIRE(!EFI_ERROR(cleared) || cleared==EFI_NOT_FOUND,L"clear BootCurrent");
    if(!EFI_ERROR(status)) {++launched;say(L"PAD2 EFI LOAD/START/RETURN PASS\r\n");break;}
    ++missing;say(L"PAD2 START FAILED; NEXT ENTRY\r\n");
  }
  REQUIRE(missing==1 && launched==1,L"failed entry fallback");
  say(L"PAD2 FAILED ENTRY FALLBACK PASS\r\n");
  Files[0]->Close(Files[0]); Files[1]->Close(Files[1]); Root->Close(Root);
  say(L"PAD2 OFFLINE EFI PROBE PASS\r\n");
  system->RuntimeServices->ResetSystem(EfiResetShutdown,EFI_SUCCESS,0,NULL);
  return EFI_SUCCESS;
fail:
  system->RuntimeServices->ResetSystem(EfiResetShutdown,EFI_ABORTED,0,NULL);
  return EFI_ABORTED;
}

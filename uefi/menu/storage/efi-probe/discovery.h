/* VM integration adapter. No physical-device qualification implied. */
#include <Protocol/BlockIo.h>
#include "../Pad2Gpt.h"
static _Alignas(4096) PAD2_GPT_WORK GptWork;
static PAD2_GPT Gpt;
static EFI_BLOCK_IO_PROTOCOL *Physical;
static EFI_DEVICE_PATH_PROTOCOL *PhysicalPath;
static UINT32 MediaId,BlockBytes;
static UINT64 LastBlock;
static size_t PhysicalPathBytes;
static const uint8_t DiskId[16]={0xca,0x12,0xb0,0xc8,0x13,0xb2,0x5d,0x4a,0x96,0xd1,0x5f,0x80,0xd8,0xbb,0xd4,0xea};
static const uint8_t PartId[16]={0xa4,0xc0,0xac,0x38,0x83,0xfc,0x7b,0x4c,0xa1,0xa0,0x54,0xab,0xbf,0x68,0x38,0x19};
static int sameMedia(void) {
  return Physical && Physical->Media && Physical->Media->MediaPresent &&
    !Physical->Media->LogicalPartition && Physical->Media->MediaId==MediaId &&
    Physical->Media->BlockSize==BlockBytes && Physical->Media->LastBlock==LastBlock;
}
static int physicalRead(void *unused,uint64_t lba,size_t bytes,uint8_t *data) {
  (void)unused;
  if (!sameMedia() || lba>LastBlock || bytes%BlockBytes ||
      bytes/BlockBytes>LastBlock-lba+1) return -1;
  EFI_STATUS s=Physical->ReadBlocks(Physical,MediaId,lba,bytes,data);
  return EFI_ERROR(s) || !sameMedia();
}
/* Firmware owns these device-path allocations; cap traversal before copying. */
static int pathLength(const EFI_DEVICE_PATH_PROTOCOL *p,size_t *bytes) {
  const uint8_t *v=(const uint8_t *)p;size_t at=0;
  if (!p)return 0;
  while (at+4<=4096) {
    size_t n=Pad2Lo16(v+at+2);if(n<4 || n>4096-at)return 0;
    if(v[at]==0x7f) {if(v[at+1]!=0xff || n!=4)return 0;*bytes=at;return 1;}
    at+=n;
  }
  return 0;
}
static int discover(EFI_BOOT_SERVICES *bs,EFI_HANDLE filesystem) {
  EFI_GUID blockGuid=EFI_BLOCK_IO_PROTOCOL_GUID,pathGuid=EFI_DEVICE_PATH_PROTOCOL_GUID;
  EFI_HANDLE *handles=NULL,chosen=NULL;UINTN count=0;unsigned matches=0;
  if(EFI_ERROR(bs->LocateHandleBuffer(ByProtocol,&blockGuid,NULL,&count,&handles)))return 0;
  for(UINTN i=0;i<count;++i) {
    EFI_BLOCK_IO_PROTOCOL *p=NULL;
    if(EFI_ERROR(bs->HandleProtocol(handles[i],&blockGuid,(VOID **)&p)) || !p ||
       !p->Media || p->Media->LogicalPartition || !p->Media->MediaPresent ||
       p->Media->IoAlign>4096 || (p->Media->IoAlign && (p->Media->IoAlign&(p->Media->IoAlign-1))))continue;
    Physical=p;MediaId=p->Media->MediaId;BlockBytes=p->Media->BlockSize;LastBlock=p->Media->LastBlock;
    PAD2_GPT_IO io={NULL,BlockBytes,LastBlock,physicalRead};
    if(Pad2GptRead(&io,&GptWork,&Gpt) && !memcmp(Gpt.DiskGuid,DiskId,16)) {chosen=handles[i];++matches;}
  }
  bs->FreePool(handles);
  if(matches!=1 || EFI_ERROR(bs->HandleProtocol(chosen,&blockGuid,(VOID **)&Physical)))return 0;
  MediaId=Physical->Media->MediaId;BlockBytes=Physical->Media->BlockSize;LastBlock=Physical->Media->LastBlock;
  PAD2_GPT_IO io={NULL,BlockBytes,LastBlock,physicalRead};
  if(!Pad2GptRead(&io,&GptWork,&Gpt) || Pad2GptEsp(&Gpt,DiskId,PartId)<0 ||
     EFI_ERROR(bs->HandleProtocol(chosen,&pathGuid,(VOID **)&PhysicalPath)) ||
     !pathLength(PhysicalPath,&PhysicalPathBytes))return 0;
  EFI_DEVICE_PATH_PROTOCOL *p=NULL;size_t n;
  if(EFI_ERROR(bs->HandleProtocol(filesystem,&pathGuid,(VOID **)&p)) || !pathLength(p,&n) ||
     n!=PhysicalPathBytes+42 || memcmp(p,PhysicalPath,PhysicalPathBytes))return 0;
  return Pad2GptHardDrive(&Gpt,(unsigned)Pad2GptEsp(&Gpt,DiskId,PartId),
                          (uint8_t *)p+PhysicalPathBytes,42);
}
/* Resolve a GPT HD()+File() short path against the validated physical disk.
 * Ambiguous cloned filesystems fail instead of choosing the first handle.
 * Other path forms remain explicitly unsupported by this prototype.
 */
static int resolve(EFI_BOOT_SERVICES *bs,const uint8_t *path,size_t bytes,uint8_t *out,size_t capacity) {
  if(!sameMedia() || bytes<52 || path[0]!=4 || path[1]!=1 || Pad2Lo16(path+2)!=42)return 0;
  int idx=Pad2GptEsp(&Gpt,DiskId,path+24);
  if(idx<0 || !Pad2GptHardDrive(&Gpt,(unsigned)idx,path,42))return 0;
  const uint8_t *f=path+42;size_t fn=Pad2Lo16(f+2);
  if(f[0]!=4 || f[1]!=4 || fn<8 || fn+46!=bytes ||
     memcmp(f+fn,"\x7f\xff\x04\0",4) || Pad2Lo16(f+4)!='\\')return 0;
  EFI_GUID fsGuid=EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID,pathGuid=EFI_DEVICE_PATH_PROTOCOL_GUID;
  EFI_HANDLE *handles=NULL;UINTN count=0;unsigned matches=0;
  if(EFI_ERROR(bs->LocateHandleBuffer(ByProtocol,&fsGuid,NULL,&count,&handles)))return 0;
  for(UINTN i=0;i<count;++i) {
    EFI_DEVICE_PATH_PROTOCOL *p=NULL;size_t n;
    if(EFI_ERROR(bs->HandleProtocol(handles[i],&pathGuid,(VOID **)&p)) || !pathLength(p,&n) ||
       n!=PhysicalPathBytes+42 || n+bytes-42>capacity ||
       memcmp(p,PhysicalPath,PhysicalPathBytes) || memcmp((uint8_t *)p+PhysicalPathBytes,path,42))continue;
    memcpy(out,p,n);memcpy(out+n,f,bytes-42);++matches;
  }
  bs->FreePool(handles);return matches==1 && sameMedia();
}

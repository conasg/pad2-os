/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Identity/geometry comparison after strict Pad2GptRead validation.
 * No device lookup, reads, mount operations, writes or authorization.
 */
#ifndef PAD2_ESP_IDENTITY_H
#define PAD2_ESP_IDENTITY_H
#include "Pad2Gpt.h"
typedef struct {
 uint8_t DiskGuid[16],PartitionGuid[16];
 uint32_t BlockBytes,PartitionNumber;
 uint64_t DiskLastBlock,FirstBlock,BlockCount;
} PAD2_ESP_IDENTITY;
typedef enum {Pad2EspIdentityOk=0,Pad2EspIdentityInvalid,Pad2EspIdentityDisk,
 Pad2EspIdentityPartition,Pad2EspIdentityGeometry,Pad2EspIdentityLinuxGeometry}
 PAD2_ESP_IDENTITY_RESULT;
/* GUIDs/geometry do not distinguish cloned disks. Caller must independently
 * bind the open parent and partition descriptors to the intended physical UFS
 * path, and revalidate identity/protection around a serialized update session.
 */
static inline PAD2_ESP_IDENTITY_RESULT Pad2EspMatchIdentity(
 const PAD2_GPT_IO *io,const PAD2_GPT *g,const PAD2_ESP_IDENTITY *e){
 if(!io||!g||!e||!g->Entries||!g->Count||g->Count>PAD2_GPT_MAX_ENTRIES||
    (g->EntryBytes!=128&&g->EntryBytes!=256)||!e->PartitionNumber||
    e->PartitionNumber>g->Count||!e->BlockCount||
    Pad2BsZero(e->DiskGuid,16)||Pad2BsZero(e->PartitionGuid,16)||
    e->BlockBytes<512||e->BlockBytes>4096||(e->BlockBytes&(e->BlockBytes-1))||
    e->DiskLastBlock==UINT64_MAX||e->FirstBlock>UINT64_MAX-(e->BlockCount-1))
  return Pad2EspIdentityInvalid;
 if(e->BlockBytes!=io->BlockBytes||e->DiskLastBlock!=io->LastBlock||
    memcmp(e->DiskGuid,g->DiskGuid,16))return Pad2EspIdentityDisk;
 int index=Pad2GptEsp(g,e->DiskGuid,e->PartitionGuid);
 if(index<0||(uint32_t)index+1!=e->PartitionNumber)return Pad2EspIdentityPartition;
 const uint8_t *p=g->Entries+(size_t)index*g->EntryBytes;
 if(Pad2Gpt64(p+32)!=e->FirstBlock||Pad2Gpt64(p+40)!=e->FirstBlock+e->BlockCount-1)
  return Pad2EspIdentityGeometry;
 return Pad2EspIdentityOk;
}
/* sysfs partition start/size are in 512-byte units, independently of logical
 * sector size. Zero/overflow and a mistaken one-to-one4K conversion fail.
 * Success is geometry agreement, not GPT validity or block-device identity.
 */
static inline PAD2_ESP_IDENTITY_RESULT Pad2EspMatchLinux512(
 const PAD2_ESP_IDENTITY *e,uint64_t start512,uint64_t count512){
 if(!e||e->BlockBytes<512||e->BlockBytes>4096||
    (e->BlockBytes&(e->BlockBytes-1))||!e->BlockCount)return Pad2EspIdentityInvalid;
 uint64_t scale=e->BlockBytes/512;
 if(e->FirstBlock>UINT64_MAX/scale||e->BlockCount>UINT64_MAX/scale)
  return Pad2EspIdentityInvalid;
 if(start512!=e->FirstBlock*scale||count512!=e->BlockCount*scale)
  return Pad2EspIdentityLinuxGeometry;
 return Pad2EspIdentityOk;
}
#endif

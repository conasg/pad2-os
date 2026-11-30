/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Bounded, fail-closed GPT discovery for the offline boot-manager prototype.
 * Requires matching primary/backup metadata; does not repair a damaged GPT.
 * 512..4096-byte sectors, up to 128 entries of 128 or 256 bytes supported.
 */
#ifndef PAD2_GPT_H
#define PAD2_GPT_H
#include "Pad2BootStore.h"
#define PAD2_GPT_MAX_ENTRIES 128
#define PAD2_GPT_TABLE_BYTES 32768
typedef struct {
  void *Context;
  uint32_t BlockBytes;
  uint64_t LastBlock;
  /* Must reject changed/absent media and short reads. Buffer is block aligned
   * by the adapter if its BlockIo implementation requires IoAlign. */
  int (*Read)(void *,uint64_t,size_t,uint8_t *);
} PAD2_GPT_IO;
typedef struct {
  uint8_t DiskGuid[16];
  uint64_t FirstUsable,LastUsable;
  uint32_t Count,EntryBytes;
  const uint8_t *Entries;
} PAD2_GPT;
typedef struct {
  uint8_t Primary[4096],Backup[4096];
  uint8_t Table[PAD2_GPT_TABLE_BYTES],Other[PAD2_GPT_TABLE_BYTES];
} PAD2_GPT_WORK;
static uint64_t Pad2Gpt64(const uint8_t *p) {
  return (uint64_t)Pad2Lo32(p)|((uint64_t)Pad2Lo32(p+4)<<32);
}
static int Pad2GptHeader(uint8_t *h,uint32_t block,uint64_t here,
                         uint64_t other,uint64_t last) {
  if (memcmp(h,"EFI PART",8) || Pad2Lo32(h+8)!=0x10000 ||
      Pad2Lo32(h+12)!=92 || Pad2Lo32(h+20) ||
      Pad2Gpt64(h+24)!=here || Pad2Gpt64(h+32)!=other ||
      Pad2Gpt64(h+40)<2 || Pad2Gpt64(h+40)>Pad2Gpt64(h+48) ||
      Pad2Gpt64(h+48)>=last || Pad2BsZero(h+56,16)) return 0;
  uint32_t crc=Pad2Lo32(h+16); memset(h+16,0,4);
  uint32_t actual=Pad2BsCrc32(h,92);
  /* Restore the exact caller-provided bytes. */
  for (unsigned i=0;i<4;++i) h[16+i]=(uint8_t)(crc>>(8*i));
  if (crc!=actual || !Pad2BsZero(h+92,block-92)) return 0;
  uint32_t n=Pad2Lo32(h+80),width=Pad2Lo32(h+84);
  if (!n || n>PAD2_GPT_MAX_ENTRIES || (width!=128 && width!=256)) return 0;
  uint64_t table=Pad2Gpt64(h+72),blocks=((uint64_t)n*width+block-1)/block;
  if (table<2 || table>last || blocks>last-table) return 0;
  if (here==1) return table+blocks<=Pad2Gpt64(h+40);
  return table>Pad2Gpt64(h+48) && table+blocks<=here;
}
/* Failure codes preserve validation behavior while identifying the failed step.
 * 1=input, 2/3=header reads, 4/5=header validation, 6=header agreement,
 * 7/8=table reads, 9=table agreement, 10=table CRC, 11=entry bounds,
 * 12=duplicate GUID/overlap. Zero means success. */
static int Pad2GptReadDetailed(const PAD2_GPT_IO *io,PAD2_GPT_WORK *w,PAD2_GPT *out,unsigned *failure) {
  if(!failure)return 0;
  *failure=1;
  if (!io || !io->Read || !w || !out || io->LastBlock<67 ||
      io->BlockBytes<512 || io->BlockBytes>4096 ||
      (io->BlockBytes&(io->BlockBytes-1))) return 0;
  uint32_t b=io->BlockBytes;
  *failure=2;if(io->Read(io->Context,1,b,w->Primary))return 0;
  *failure=3;if(io->Read(io->Context,io->LastBlock,b,w->Backup))return 0;
  *failure=4;if(!Pad2GptHeader(w->Primary,b,1,io->LastBlock,io->LastBlock))return 0;
  *failure=5;if(!Pad2GptHeader(w->Backup,b,io->LastBlock,1,io->LastBlock))return 0;
  const uint8_t *h=w->Primary,*back=w->Backup;
  *failure=6;
  if (memcmp(h+40,back+40,32) || memcmp(h+80,back+80,12)) return 0;
  uint32_t n=Pad2Lo32(h+80),width=Pad2Lo32(h+84),size=n*width;
  size_t bytes=(size+b-1)&~(size_t)(b-1);
  *failure=7;if(io->Read(io->Context,Pad2Gpt64(h+72),bytes,w->Table))return 0;
  *failure=8;if(io->Read(io->Context,Pad2Gpt64(back+72),bytes,w->Other))return 0;
  *failure=9;if(memcmp(w->Table,w->Other,size))return 0;
  *failure=10;if(Pad2BsCrc32(w->Table,size)!=Pad2Lo32(h+88))return 0;
  for (uint32_t i=0;i<n;++i) {
    const uint8_t *e=w->Table+i*width;
    if (Pad2BsZero(e,16)) continue;
    uint64_t first=Pad2Gpt64(e+32),last=Pad2Gpt64(e+40);
    *failure=11;
    if (Pad2BsZero(e+16,16) || first<Pad2Gpt64(h+40) ||
        first>last || last>Pad2Gpt64(h+48)) return 0;
    for (uint32_t j=0;j<i;++j) {
      const uint8_t *p=w->Table+j*width;
      if (Pad2BsZero(p,16)) continue;
      *failure=12;
      if (!memcmp(e+16,p+16,16) ||
          (first<=Pad2Gpt64(p+40) && last>=Pad2Gpt64(p+32))) return 0;
    }
  }
  memcpy(out->DiskGuid,h+56,16);out->FirstUsable=Pad2Gpt64(h+40);
  out->LastUsable=Pad2Gpt64(h+48);out->Count=n;out->EntryBytes=width;
  out->Entries=w->Table;*failure=0;return 1;
}
static int Pad2GptRead(const PAD2_GPT_IO *io,PAD2_GPT_WORK *w,PAD2_GPT *out) {
  unsigned failure;return Pad2GptReadDetailed(io,w,out,&failure);
}
static int Pad2GptEsp(const PAD2_GPT *g,const uint8_t disk[16],const uint8_t part[16]) {
  static const uint8_t esp[16]={0x28,0x73,0x2a,0xc1,0x1f,0xf8,0xd2,0x11,0xba,0x4b,0,0xa0,0xc9,0x3e,0xc9,0x3b};
  if (memcmp(g->DiskGuid,disk,16)) return -1;
  for (uint32_t i=0;i<g->Count;++i) {
    const uint8_t *e=g->Entries+i*g->EntryBytes;
    if (!memcmp(e,esp,16) && !memcmp(e+16,part,16)) return (int)i;
  }
  return -1;
}
/* Match a standard GPT HardDrive node to already validated disk metadata.
 * The resolver must also bind the handle to this physical disk's device path;
 * the partition GUID alone cannot distinguish a cloned attached disk. */
static int Pad2GptHardDrive(const PAD2_GPT *g,unsigned index,const uint8_t *node,size_t n) {
  if (index>=g->Count || n!=42 || node[0]!=4 || node[1]!=1 ||
      Pad2Lo16(node+2)!=42 || node[40]!=2 || node[41]!=2 ||
      Pad2Lo32(node+4)!=index+1) return 0;
  const uint8_t *e=g->Entries+index*g->EntryBytes;
  return !memcmp(node+24,e+16,16) && Pad2Gpt64(node+8)==Pad2Gpt64(e+32) &&
         Pad2Gpt64(node+16)==Pad2Gpt64(e+40)-Pad2Gpt64(e+32)+1;
}
#endif

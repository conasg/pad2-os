/* Remove one EFI boot entry without touching platform routes (Android/Linux)
 * or unrelated options. Pure bounded transform; caller holds the store lock
 * and commits the result with Pad2BootStoreCommit. Every remaining record
 * (other options, opaque optional data, timeout) is copied byte for byte.
 * Refuses pending BootNext and refuses removing the last auto-bootable entry.
 */
#ifndef PAD2_BOOT_REMOVE_H
#define PAD2_BOOT_REMOVE_H
#include "Pad2BootDefault.h"
enum Pad2RemoveStatus {
  Pad2RemoveOk,
  Pad2RemoveInvalid,
  Pad2RemoveNotFound,
  Pad2RemoveProtected,
  Pad2RemoveLastEntry
};

static enum Pad2RemoveStatus Pad2BootRemove(
 const uint8_t *payload,size_t bytes,uint16_t number,
 uint8_t *out,size_t capacity,size_t *written) {
 PAD2_BOOT_REGISTRY r;unsigned sequence[PAD2_STORE_MAX_OPTIONS];
 if(!payload||!out||!written||capacity<bytes||
    ((uintptr_t)out<(uintptr_t)payload+bytes&&(uintptr_t)payload<(uintptr_t)out+capacity)||
    !Pad2BootRegistryParse(payload,bytes,&r)||r.HasNext||
    (r.HasTimeout&&r.Timeout>60))return Pad2RemoveInvalid;
 int seqCount=Pad2BootSequence(&r,0,sequence);
 if(seqCount<=0)return Pad2RemoveInvalid;
 int index=Pad2BootFind(&r,number);
 if(index<0)return Pad2RemoveNotFound;
 /* Never allow removing built-in platform Android or Linux routes. */
 const char *kind=Pad2BootKind(r.Option[index],r.OptionBytes[index]);
 if(!strcmp(kind,"android")||!strcmp(kind,"linux"))return Pad2RemoveProtected;
 /* Ensure at least one auto-bootable entry remains after removal. */
 unsigned remainingAuto=0;
 for(int i=0;i<seqCount;++i)if(r.Number[sequence[i]]!=number)++remainingAuto;
 if(!remainingAuto)return Pad2RemoveLastEntry;

 uint16_t newOrder[PAD2_STORE_MAX_OPTIONS];unsigned newOrderCount=0;
 for(unsigned i=0;i<r.OrderCount;++i)
  if(r.Order[i]!=number)newOrder[newOrderCount++]=r.Order[i];
 if(!newOrderCount)return Pad2RemoveLastEntry;

 size_t at=0,dest=0;
 while(at<bytes){
  uint16_t rkind=Pad2Lo16(payload+at),rnum=Pad2Lo16(payload+at+2);
  size_t len=Pad2Lo32(payload+at+4),record=8+len+((4-(len&3))&3);
  if(rkind==4&&rnum==number){
   /* Omit the removed option record. */
  }else if(rkind==1){
   size_t orderBytes=2*(size_t)newOrderCount;
   size_t orderTotal=8+orderBytes+((4-(orderBytes&3))&3);
   if(dest+orderTotal>capacity)return Pad2RemoveInvalid;
   memset(out+dest,0,orderTotal);
   out[dest]=1;out[dest+1]=0;out[dest+2]=0;out[dest+3]=0;
   for(unsigned b=0;b<4;++b)out[dest+4+b]=(uint8_t)(orderBytes>>(8*b));
   for(unsigned i=0;i<newOrderCount;++i){
    out[dest+8+2*i]=(uint8_t)newOrder[i];
    out[dest+8+2*i+1]=(uint8_t)(newOrder[i]>>8);
   }
   dest+=orderTotal;
  }else{
   if(dest+record>capacity)return Pad2RemoveInvalid;
   memcpy(out+dest,payload+at,record);dest+=record;
  }
  at+=record;
 }
 PAD2_BOOT_REGISTRY check;unsigned after[PAD2_STORE_MAX_OPTIONS];
 if(!Pad2BootRegistryParse(out,dest,&check)||Pad2BootSequence(&check,0,after)<=0||
    Pad2BootFind(&check,number)>=0||check.Count+1!=r.Count)
  return Pad2RemoveInvalid;
 *written=dest;return Pad2RemoveOk;
}
#endif

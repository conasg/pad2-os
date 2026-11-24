/* Append a selectable EFI option without replacing any existing option or
 * changing the default. Pure bounded transform; caller holds the store lock.
 * Existing option payloads and optional data are preserved byte for byte.
 */
#ifndef PAD2_BOOT_APPEND_H
#define PAD2_BOOT_APPEND_H
#include "Pad2BootSelection.h"
enum Pad2AppendStatus {Pad2AppendOk,Pad2AppendPresent,Pad2AppendInvalid,Pad2AppendFull,Pad2AppendConflict};
static void Pad2Ba16(uint8_t *p,uint16_t n){p[0]=(uint8_t)n;p[1]=(uint8_t)(n>>8);}
static void Pad2Ba32(uint8_t *p,uint32_t n){for(unsigned i=0;i<4;++i)p[i]=(uint8_t)(n>>(8*i));}
static int Pad2BaOverlap(const uint8_t *a,size_t an,const uint8_t *b,size_t bn){
 uintptr_t ap=(uintptr_t)a,bp=(uintptr_t)b;return ap<=bp?bp-ap<an:ap-bp<bn;
}
static enum Pad2AppendStatus Pad2BootAppend(
 const uint8_t *payload,size_t bytes,const uint8_t *option,size_t optionBytes,
 uint8_t *out,size_t capacity,size_t *written,uint16_t *number) {
 PAD2_BOOT_REGISTRY r;PAD2_LOAD_OPTION_VIEW v;unsigned sequence[PAD2_STORE_MAX_OPTIONS];
 if(!payload||!option||!out||!written||!number||
    Pad2BaOverlap(out,capacity,payload,bytes)||Pad2BaOverlap(out,capacity,option,optionBytes)||
    !Pad2BootRegistryParse(payload,bytes,&r)||r.HasNext||
    (r.HasTimeout&&r.Timeout>60)||Pad2BootSequence(&r,0,sequence)<=0||
    !Pad2LoadOptionView(option,optionBytes,&v)||!Pad2LoadOptionAutoBoot(&v))return Pad2AppendInvalid;
 for(unsigned i=0;i<r.Count;++i){
  if(r.OptionBytes[i]==optionBytes&&!memcmp(r.Option[i],option,optionBytes)){
   int inOrder=0;for(unsigned j=0;j<r.OrderCount;++j)if(r.Order[j]==r.Number[i])inOrder=1;
   if(!inOrder)return Pad2AppendConflict;
   *number=r.Number[i];*written=0;return Pad2AppendPresent;
  }
  PAD2_LOAD_OPTION_VIEW old;
  if(!Pad2LoadOptionView(r.Option[i],r.OptionBytes[i],&old))return Pad2AppendInvalid;
  /* Do not create a second label/option for an existing exact device path. */
  if(old.FilePathBytes==v.FilePathBytes&&!memcmp(r.Option[i]+old.FilePathOffset,option+v.FilePathOffset,v.FilePathBytes))return Pad2AppendConflict;
 }
 if(r.Count==PAD2_STORE_MAX_OPTIONS||r.OrderCount==PAD2_STORE_MAX_OPTIONS)return Pad2AppendFull;
 unsigned chosen=0;
 for(;;){
  int used=Pad2BootFind(&r,(uint16_t)chosen)>=0;
  for(unsigned i=0;i<r.OrderCount;++i)if(r.Order[i]==chosen)used=1;
  if(!used)break;
  if(++chosen>65535)return Pad2AppendFull;
 }
 size_t orderBytes=2*(r.OrderCount+1),orderTotal=8+orderBytes+((4-(orderBytes&3))&3);
 size_t optionTotal=8+optionBytes+((4-(optionBytes&3))&3);
 size_t oldOrderBytes=2*r.OrderCount,oldOrderTotal=8+oldOrderBytes+((4-(oldOrderBytes&3))&3);
 size_t total=bytes-oldOrderTotal+orderTotal+optionTotal;
 if(total>PAD2_STORE_BODY_BYTES-32||total>capacity)return Pad2AppendFull;
 size_t at=0,dest=0;
 while(at<bytes){
  size_t len=Pad2Lo32(payload+at+4),record=8+len+((4-(len&3))&3);
  if(Pad2Lo16(payload+at)==1){
   memset(out+dest,0,orderTotal);Pad2Ba16(out+dest,1);Pad2Ba32(out+dest+4,(uint32_t)orderBytes);
   memcpy(out+dest+8,payload+at+8,oldOrderBytes);Pad2Ba16(out+dest+8+oldOrderBytes,(uint16_t)chosen);dest+=orderTotal;
  }else{memcpy(out+dest,payload+at,record);dest+=record;}
  at+=record;
 }
 memset(out+dest,0,optionTotal);Pad2Ba16(out+dest,4);Pad2Ba16(out+dest+2,(uint16_t)chosen);
 Pad2Ba32(out+dest+4,(uint32_t)optionBytes);memcpy(out+dest+8,option,optionBytes);dest+=optionTotal;
 if(dest!=total||!Pad2BootRegistryParse(out,dest,&r))return Pad2AppendInvalid;
 *written=dest;*number=(uint16_t)chosen;return Pad2AppendOk;
}
#endif

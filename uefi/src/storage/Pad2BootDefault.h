/* Make one existing, automatically bootable entry the default (first in
 * BootOrder). Pure bounded transform; caller holds the store lock and commits
 * the result with Pad2BootStoreCommit. Only the order record changes: every
 * other record (options, timeout) is copied byte for byte, and the payload
 * length is unchanged. A pending BootNext is refused, as everywhere else.
 */
#ifndef PAD2_BOOT_DEFAULT_H
#define PAD2_BOOT_DEFAULT_H
#include "Pad2BootSelection.h"
enum Pad2DefaultStatus {Pad2DefaultOk,Pad2DefaultAlready,Pad2DefaultInvalid,Pad2DefaultNotFound};

static enum Pad2DefaultStatus Pad2BootSetDefault(
 const uint8_t *payload,size_t bytes,uint16_t number,
 uint8_t *out,size_t capacity,size_t *written) {
 PAD2_BOOT_REGISTRY r;unsigned sequence[PAD2_STORE_MAX_OPTIONS];PAD2_LOAD_OPTION_VIEW v;
 if(!payload||!out||!written||capacity<bytes||
    ((uintptr_t)out<(uintptr_t)payload+bytes&&(uintptr_t)payload<(uintptr_t)out+capacity)||
    !Pad2BootRegistryParse(payload,bytes,&r)||r.HasNext||(r.HasTimeout&&r.Timeout>60)||
    Pad2BootSequence(&r,0,sequence)<=0)return Pad2DefaultInvalid;
 int index=Pad2BootFind(&r,number),position=-1;
 for(unsigned i=0;i<r.OrderCount;++i)if(r.Order[i]==number)position=(int)i;
 if(index<0||position<0)return Pad2DefaultNotFound;
 if(!Pad2LoadOptionView(r.Option[index],r.OptionBytes[index],&v)||!Pad2LoadOptionAutoBoot(&v))
  return Pad2DefaultNotFound;
 /* The menu boots the first automatically bootable entry in order. */
 if(r.Option[sequence[0]]==r.Option[index]){*written=0;return Pad2DefaultAlready;}
 memcpy(out,payload,bytes);
 size_t at=0;
 while(at<bytes){
  size_t len=Pad2Lo32(payload+at+4);
  if(Pad2Lo16(payload+at)==1){
   uint8_t *order=out+at+8;
   for(int i=position;i>0;--i){order[2*i]=order[2*i-2];order[2*i+1]=order[2*i-1];}
   order[0]=(uint8_t)number;order[1]=(uint8_t)(number>>8);
  }
  at+=8+len+((4-(len&3))&3);
 }
 PAD2_BOOT_REGISTRY check;unsigned after[PAD2_STORE_MAX_OPTIONS];
 if(!Pad2BootRegistryParse(out,bytes,&check)||Pad2BootSequence(&check,0,after)<=0||
    check.Number[after[0]]!=number||check.OrderCount!=r.OrderCount||check.Count!=r.Count)
  return Pad2DefaultInvalid;
 *written=bytes;return Pad2DefaultOk;
}

/* "android", "linux" (built-in platform route), "efi" (file path), or "other". */
static const char *Pad2BootKind(const uint8_t *option,size_t bytes) {
 static const uint8_t platform[16]={0x92,0x78,0xf9,0xc9,0x5b,0xd2,0x59,0x4e,0x95,0xa6,0x09,0x3b,0x1f,0xa9,0x0f,0xc8};
 PAD2_LOAD_OPTION_VIEW v;
 if(!Pad2LoadOptionView(option,bytes,&v)||v.FilePathBytes<4)return "other";
 const uint8_t *p=option+v.FilePathOffset;
 if(p[0]==4&&p[1]==3&&v.FilePathBytes>=21&&Pad2Lo16(p+2)==21&&!memcmp(p+4,platform,16))
  return p[20]==0?"android":p[20]==1?"linux":"other";
 for(size_t at=0;at+4<=v.FilePathBytes;){
  unsigned type=p[at],sub=p[at+1],len=Pad2Lo16(p+at+2);
  if(len<4||len>v.FilePathBytes-at)break;
  if(type==4&&sub==4)return "efi";
  if(type==0x7f)break;
  at+=len;
 }
 return "other";
}
#endif

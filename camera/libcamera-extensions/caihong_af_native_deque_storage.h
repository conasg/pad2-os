/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <cstddef>
#include <cstdint>
namespace libcamera::caihong {
/* Original4F7E8/502A8 grow-back for1024-word blocks. Explicit owned-memory
 * backend only: no native executable callback. Qualification is recorded by
 * caf-deque-storage-a64; this header alone is not proof of production lifetime.
 * Header fields: allocation,begin,end,capacity,start,size (six uint64 words).
 * Allocation role2 denotes pointer map; role3 denotes4096-byte element block.
 */
struct NativeAfDequeStorage {
 template<class M>static bool append(M&m,uint64_t q,uint64_t block){
  auto base=m.q(q),begin=m.q(q+8),end=m.q(q+16),cap=m.q(q+24);
  if(end==cap){
   if(begin<=base)return false;
   uint64_t shift=(((begin-base)/8+1)/2)*8;
   m.move(begin-shift,begin,end-begin);begin-=shift;end-=shift;
   m.q(q+8,begin);m.q(q+16,end);
  }
  if(end>cap||cap-end<8)return false;
  m.q(end,block);m.q(q+16,end+8);return true;
 }
 template<class M>static bool grow(M&m,uint64_t q){
  if(!m.valid(q,48))return false;
  auto base=m.q(q),begin=m.q(q+8),end=m.q(q+16),cap=m.q(q+24),start=m.q(q+32),size=m.q(q+40);
  if(!base){if(begin||end||cap||start||size)return false;}
  else if(begin<base||end<begin||cap<end||(begin-base)%8||(end-base)%8||(cap-base)%8||cap-base>32768||!m.valid(base,cap-base))return false;
  uint64_t count=(end-begin)/8,capacity=(cap-base)/8;
  if(count){uint64_t maximum=count*1024-1;if(start>maximum||size>maximum-start)return false;}
  else if(start||size)return false;
  if(start>=1024){
   if(!count)return false;
   auto block=m.q(begin);m.q(q+32,start-1024);m.q(q+8,begin+8);
   return append(m,q,block);
  }
  if(count<capacity){
   auto block=m.allocate(4096,3);if(!block)return false;
   if(end==cap){
    //4FD70/50830 prepends, then the caller removes/re-appends that same slot.
    // Keep its otherwise-unused slot write as well as the final logical order.
    if(begin<base+8)return false;
    m.q(begin-8,block);m.q(q+8,begin-8);auto first=m.q(begin-8);m.q(q+8,begin);
    return append(m,q,first);
   }
   return append(m,q,block);
  }
  if(capacity>2048)return false;
  uint64_t nextCapacity=capacity?capacity*2:1;
  auto map=m.allocate(nextCapacity*8,2);if(!map)return false;
  auto block=m.allocate(4096,3);if(!block)return false;
  m.q(map+count*8,block);
  if(count)m.move(map,begin,count*8);
  m.q(q,map);m.q(q+8,map);m.q(q+16,map+(count+1)*8);m.q(q+24,map+nextCapacity*8);
  if(base)m.release(base);
  return true;
 }
};
}

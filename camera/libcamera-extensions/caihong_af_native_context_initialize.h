/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <span>
#include <cstdint>
#include <cstring>
#include <algorithm>
namespace libcamera::caihong {
/* Fresh-context branch of original297E8, before tuning selection2A014.
 * One owner supplies eleven distinct, live, non-overlapping buffers and opaque
 * tokens. This does not reuse Android's global context slots or reconstruct
 * manager/subobject initialization, selected tuning or physical input units.
 */
struct NativeAfContextInitialize {
 static constexpr size_t Size=0x13bcc0;
 static constexpr std::array<size_t,11> Offsets{1440,1448,1456,1472,1480,1488,2056,2064,2080,2088,3640};
 template<class T>static void put(std::span<uint8_t>b,size_t at,T v){std::memcpy(b.data()+at,&v,sizeof(v));}
 static bool fresh(std::span<uint8_t>context,const std::array<uint64_t,11>&tokens,
                   const std::array<std::span<uint8_t>,11>&buffers){
  if(context.size()!=Size)return false;
  auto overlaps=[](std::span<uint8_t>a,std::span<uint8_t>b){auto x=reinterpret_cast<uintptr_t>(a.data()),y=reinterpret_cast<uintptr_t>(b.data());return x<=y?y-x<a.size():x-y<b.size();};
  for(size_t i=0;i<11;++i){
   size_t need=i==10?280:800;
   if(!tokens[i]||tokens[i]>UINT64_MAX-need||buffers[i].size()!=need||overlaps(context,buffers[i]))return false;
   for(size_t j=0;j<i;++j){
    if(overlaps(buffers[i],buffers[j]))return false;
    size_t other=j==10?280:800;
    if(tokens[i]<=tokens[j]?tokens[j]-tokens[i]<need:tokens[i]-tokens[j]<other)return false;
   }
  }
  std::fill(context.begin(),context.end(),0);
  // Original42EA0 monitor constructor writes only zero into the fresh context.
  put(context,2640,UINT32_MAX);put(context,2648,UINT32_MAX);
  for(size_t i=0;i<11;++i){std::fill(buffers[i].begin(),buffers[i].end(),0);put(context,Offsets[i],tokens[i]);}
  context[14344]=50;context[14345]=49;put(context,13268,uint16_t(0xffff));put(context,13272,UINT32_MAX);
  return true;
 }
};
}

/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_manager_data.h"
#include "caihong_af_native_context_initialize.h"
#include <cstring>
namespace libcamera::caihong {
/* Full original2B2F8 manager output before selected tuning2A014. Context and
 * its eleven buffers are initialized by their separate owner. This component
 * preserves every original unwritten manager byte. Addresses are logical
 * region identities, never executable pointers. Fresh-context domain only.
 */
struct NativeAfManagerInitialize {
 static constexpr size_t Size=22608;
 using B=std::span<uint8_t>;using R=std::span<const uint8_t>;
 static bool construct(B manager,uint64_t self,uint64_t context,R init,const std::array<uint64_t,12>&tokens,B nodes){
  if(nodes.size()!=480||manager.size()!=Size||init.size()<184||!self||!context||
     self>UINT64_MAX-Size||context>UINT64_MAX-NativeAfContextInitialize::Size||
     (self<context+NativeAfContextInitialize::Size&&context<self+Size))return false;
  uint64_t tuning;std::memcpy(&tuning,init.data()+176,8);if(tuning||init[0]>=8)return false;
  const uintptr_t m=reinterpret_cast<uintptr_t>(manager.data()),i=reinterpret_cast<uintptr_t>(init.data());
  if(m<i+init.size()&&i<m+manager.size())return false;
  for(size_t n=0;n<12;++n){
   if(!tokens[n]||tokens[n]>UINT64_MAX-40||
      (tokens[n]<self+Size&&self<tokens[n]+40)||
      (tokens[n]<context+NativeAfContextInitialize::Size&&context<tokens[n]+40))return false;
   for(size_t j=0;j<n;++j)if(tokens[n]<tokens[j]+40&&tokens[j]<tokens[n]+40)return false;
  }
  const uintptr_t b=reinterpret_cast<uintptr_t>(nodes.data());
  if((b<m+Size&&m<b+480)||(b<i+init.size()&&i<b+480))return false;
  for(size_t n=0;n<Size;++n)if(native_manager_detail::Mask[n])manager[n]=native_manager_detail::Values[n];
  manager[8]=init[0];
  auto q=[&](size_t offset,uint64_t value){std::memcpy(manager.data()+offset,&value,8);};
  q(16,context);q(19656,self+19664);q(152+2976,self+21440);q(152+2984,context);
  q(4256+64,self+21440);q(4256+72,context);
  q(4208,self+4216);q(4232,self+4240);q(19632,self+19640);
  // Original432E4 inserts keys1,2,4,8 into each of three maps. Its
  // red-black rotations leave key2 at the root, key1 left and key4
  // right, with red key8 below key4. The fourth map stays empty.
  std::fill(nodes.begin(),nodes.end(),0);
  auto nq=[&](size_t n,size_t offset,uint64_t value){std::memcpy(nodes.data()+n*40+offset,&value,8);};
  for(size_t g=0;g<3;++g){
   size_t one=g,two=g+3,four=g+6,eight=g+9;uint64_t sentinel=self+19544+24+24*g;
   q(19544+16+24*g,tokens[one]);q(19544+24+24*g,tokens[two]);
   nq(one,16,tokens[two]);nodes[one*40+24]=1;nodes[one*40+28]=1;
   nq(two,0,tokens[one]);nq(two,8,tokens[four]);nq(two,16,sentinel);nodes[two*40+24]=1;nodes[two*40+28]=2;
   nq(four,8,tokens[eight]);nq(four,16,tokens[two]);nodes[four*40+24]=1;nodes[four*40+28]=4;
   nq(eight,16,tokens[four]);nodes[eight*40+28]=8;
  }return true;
 }
};
}

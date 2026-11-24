/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_outer_search_data.h"
#include <span>
#include <algorithm>
#include <cstring>
namespace libcamera::caihong {
/* Original45B7C search parent,7B3D0 full-sweep and742E0 control construction.
 * Exact written-byte mask preserves reserved bytes. Two undefined original
 * input-stack words are explicit caller inputs, never presumed Android tuning.
 * Allocated CAF/control/primary tokens are supplied by an owning runtime;
 * this reproduces parent bindings, not allocation/child initialization itself.
 */
struct NativeOuterAfInitialize {
 struct InputResidue{uint32_t at80=0,at100=0;};
 template<class T>static void put(std::span<uint8_t>b,size_t at,T v){std::memcpy(b.data()+at,&v,sizeof(v));}
 static bool search(std::span<uint8_t>b,uint64_t manager,uint64_t caf,uint64_t control,uint64_t primary,uint32_t firstEnable,uint32_t secondEnable,InputResidue residue){
  if(b.size()!=848)return false;
  if(manager&&(!caf||!control||!primary||caf==control||caf==primary||control==primary))return false;
  for(size_t i=0;i<848;++i)if(native_outer_detail::Mask[i])b[i]=native_outer_detail::Values[i];
  put(b,80,residue.at80);put(b,100,residue.at100);put(b,824,manager);
  if(manager){put(b,136,caf);put(b,352,control);put(b,328,primary);put(b,344,uint32_t(secondEnable==1?(firstEnable==1?2:1):0));}
  return true;
 }
 static bool fullSweep(std::span<uint8_t>b,uint64_t manager){
  if(b.size()!=32)return false;
  put(b,0,manager);put(b,20,uint32_t(0));put(b,8,uint32_t(1));put(b,28,uint32_t(0));put(b,24,uint16_t(0));put(b,12,uint64_t(0x34600000000));return true;
 }
 static bool control(std::span<uint8_t>b){if(b.size()!=24)return false;std::fill(b.begin(),b.end(),0);return true;}
};
}

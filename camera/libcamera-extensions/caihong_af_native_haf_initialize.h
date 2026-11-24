/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_haf_data.h"
#include "caihong_af_native_tuning_bind.h"
namespace libcamera::caihong {
/* Original50E98 whole-HAF parent stores assembled with independently computed
 * C++child outputs. No source executable/state is imported. Self references
 * are symbolic region identities, never host pointers or callable code.
 */
struct NativeHafInitialize {
 using B=std::span<uint8_t>;using R=std::span<const uint8_t>;
 static uint64_t token(R b,size_t at){uint64_t v;std::memcpy(&v,b.data()+at,8);return v;}
 static void put(B b,size_t at,uint64_t v){std::memcpy(b.data()+at,&v,8);}
 static bool assemble(B b,uint64_t identity,uint64_t manager,R search,R arbitration,R fullSweep,R control){
  if(b.size()!=7680||!identity||identity>UINT64_MAX-7680||search.size()!=848||arbitration.size()!=2408||fullSweep.size()!=32||control.size()!=24)return false;
  for(R part:{search,arbitration,fullSweep,control})if(NativeAfTuningBind::overlap(b,part))return false;
  if(token(search,824)!=manager||token(fullSweep,0)!=manager||(manager&&token(arbitration,2400)!=manager))return false;
  for(size_t i=0;i<7680;++i)if(native_haf_detail::Mask[i])b[i]=native_haf_detail::Values[i];
  std::memcpy(b.data()+360,search.data(),848);std::memcpy(b.data()+3416,arbitration.data(),2408);std::memcpy(b.data()+5840,fullSweep.data(),32);std::memcpy(b.data()+5872,control.data(),24);
  put(b,3400,manager);put(b,5832,manager);put(b,7592,identity+7592);put(b,7600,identity+7592);return true;
 }
};
}

/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_context_initialize.h"
#include "caihong_af_native_tuning_bind.h"
namespace libcamera::caihong {
/* Original538B8 control defaults,53B10 resolved Android property values,
 * 39238 temperature-calibration input copy. No host property API is called;
 * caller supplies explicitly resolved signed32 values (absent defaults0).
 * Platform meaning/actual selected initialization payload remain separate.
 */
struct NativeAfControlInitialize {
 using B=std::span<uint8_t>;using R=std::span<const uint8_t>;
 template<class T>static void put(B b,size_t at,T v){std::memcpy(b.data()+at,&v,sizeof(v));}
 static uint32_t word(R b,size_t at){uint32_t v;std::memcpy(&v,b.data()+at,4);return v;}
 static bool control(B c,R init){
  if(c.size()!=NativeAfContextInitialize::Size||init.size()<176||NativeAfTuningBind::overlap(c,init))return false;
  put(c,88,uint32_t(0));put(c,24,uint64_t(0));put(c,68,UINT64_MAX);put(c,3604,uint32_t(0));put(c,32,uint64_t(0));put(c,200,uint32_t(1));
  for(size_t at:{212u,224u,276u,264u,1384u})put(c,at,uint32_t(0));c[220]=0;
  put(c,232,uint64_t(0));put(c,240,uint16_t(0));put(c,244,uint64_t(0));put(c,256,uint64_t(0));
  put(c,196,word(init,152));put(c,252,word(init,172));put(c,216,word(init,168));return true;
 }
 static bool properties(B c,int32_t fullSweep,int32_t manual,int32_t setRoi){
  if(c.size()!=NativeAfContextInitialize::Size)return false;
  put(c,1372,fullSweep);put(c,1368,manual);put(c,1376,setRoi);return true;
 }
 static bool temperature(B c,R input){
  if(c.size()!=NativeAfContextInitialize::Size||input.size()!=88||NativeAfTuningBind::overlap(c,input))return false;
  std::memcpy(c.data()+12236,input.data(),88);return true;
 }
};
}

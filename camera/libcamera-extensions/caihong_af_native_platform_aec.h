/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_android_aec.h"
#include "caihong_af_native_tuning_bind.h"
#include <cmath>
namespace libcamera::caihong {
/* OplusAFIO ReadAECInput's grid/exposure-information/frame-duration publication slices.
 * Only the named data-producing slices, not CFI/vendor-tag lookup or HDR
 * exposure-array enumeration. Output ambient bytes remain caller-owned.
 * Exposure duration is copied verbatim; frame period is in nanoseconds as
 * established by original integer1e9/period and period/1000 instructions.
 */
struct NativeAfPlatformAec {
 using B=std::span<uint8_t>;using R=std::span<const uint8_t>;
 template<class T>static T read(R b,size_t at){T v;std::memcpy(&v,b.data()+at,sizeof(v));return v;}
 template<class T>static void put(B b,size_t at,T v){std::memcpy(b.data()+at,&v,sizeof(v));}
 static uint32_t unsigned32(float v){return std::isnan(v)||v<=0?0:v>=4294967296.0f?UINT32_MAX:uint32_t(v);}
 static bool publish(B out,R frameInfo,R exposureInfo,uint32_t exposureIndex,uint64_t lumaToken,
                     uint64_t periodNs,uint64_t&durationUs){
  B duration{reinterpret_cast<uint8_t*>(&durationUs),8};
  if(out.size()!=308||frameInfo.size()!=1112||exposureInfo.size()!=196||exposureIndex>1||!lumaToken||!periodNs||
     NativeAfTuningBind::overlap(out,frameInfo)||NativeAfTuningBind::overlap(out,exposureInfo)||
     NativeAfTuningBind::overlap(duration,out)||NativeAfTuningBind::overlap(duration,frameInfo)||NativeAfTuningBind::overlap(duration,exposureInfo))return false;
  auto copy=[&](size_t dst,R source,size_t at,size_t n){std::copy_n(source.begin()+at,n,out.begin()+dst);};
  copy(36,frameInfo,0,8);put(out,24,lumaToken);put(out,32,uint32_t(256));
  copy(56,frameInfo,16,4);copy(76,frameInfo,1072,32);copy(108,frameInfo,1104,8);
  put(out,20,read<uint32_t>(exposureInfo,8)?100.0f:0.0f);
  float lux=read<float>(exposureInfo,144);put(out,0,read<uint32_t>(exposureInfo,144));put(out,4,unsigned32(lux));
  copy(12,exposureInfo,40+32*exposureIndex,4);copy(48,exposureInfo,32+32*exposureIndex,8);
  auto preflash=read<uint32_t>(exposureInfo,4);put(out,64,uint32_t(preflash==3));put(out,68,preflash);
  copy(8,exposureInfo,180,4);copy(72,exposureInfo,184,4);
  copy(300,exposureInfo,188,8);put(out,16,uint32_t(1000000000ull/periodNs));durationUs=periodNs/1000;
  return true;
 }
};
}

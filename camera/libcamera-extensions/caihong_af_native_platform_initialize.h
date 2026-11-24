/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_tuning_bind.h"
namespace libcamera::caihong {
/* Original generic CamX processor HAFInitial assembly and wrapper copy.
 * IO source is the116-byte region at OplusAFIOUtil+25952. Six control
 * words are the already selected values written at payload152..172.
 * This does not choose ROI policy/capabilities or invent calibration values.
 * The selected tuning token is supplied after original parser selection.
 */
struct NativeAfPlatformInitialize {
 using B=std::span<uint8_t>;using R=std::span<const uint8_t>;
 static bool build(B output,uint32_t camera,R io,std::array<uint32_t,6>controls,uint64_t selected){
  if(output.size()!=184||io.size()!=116||camera>=8||!selected||NativeAfTuningBind::overlap(output,io))return false;
  uint32_t count;std::memcpy(&count,io.data(),4);if(count>9)return false;
  std::array<uint8_t,184>result{};
  auto put=[&](size_t o,const auto&v){std::memcpy(result.data()+o,&v,sizeof(v));};
  put(0,camera);put(64,count);std::memcpy(result.data()+148,io.data()+84,4);
  // Preserve native ordering: for large counts this copy overlaps metadata
  // later explicitly replaced by the selected control words.
  std::memcpy(result.data()+68,io.data()+4,size_t(count)*12);
  for(size_t i=0;i<6;++i)put(152+4*i,controls[i]);put(176,selected);
  std::copy(result.begin(),result.end(),output.begin());return true;
 }
};
}

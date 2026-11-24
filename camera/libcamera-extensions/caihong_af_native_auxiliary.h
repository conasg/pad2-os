/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_pd_decisions.h"
#include "caihong_af_native_caf_control.h"
#include <span>
namespace libcamera::caihong {
/* Original remaining CAF leaves497B0/499E4/4A7F0/80D44. Caller supplies the
 * selected OEM table; no replacement focus/refocus thresholds are introduced. */
struct NativeCafAuxiliary {
 static bool stop(uint32_t stopRequested,uint32_t alternate,uint32_t stage){return NativeCafControl::changed(stopRequested,alternate,stage);}
 using SmoothState=NativeCafControl::OffsetState;
 static int32_t smooth(SmoothState&s,uint32_t first,uint16_t current,uint16_t offset,int32_t minimum,int32_t maximum){return NativeCafControl::offset(s,first,current,offset,minimum,maximum);}
 template<class Log10>static std::optional<float> gain(float gain,std::span<const float>thresholds,std::span<const float>values,Log10 log10){
  if(thresholds.size()!=5||values.size()!=5||std::isnan(gain)||gain<0)return std::nullopt;
  for(size_t i=0;i<5;++i)if(!std::isfinite(thresholds[i])||!std::isfinite(values[i])||(i&&thresholds[i]<=thresholds[i-1]))return std::nullopt;
  float db=log10(gain)*20.f;if(db<=thresholds[0])return values[0];if(db>thresholds[4])return values[4];size_t i=1;while(db>thresholds[i])++i;
  float product=(db-thresholds[i-1])*(values[i]-values[i-1]);return product/(thresholds[i]-thresholds[i-1])+values[i-1];
 }
};
} // namespace libcamera::caihong

/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_tuning_bind.h"
namespace libcamera::caihong {
/* Original genericCamX IO initialization21319F8..2131B34, non-override
 * EEPROM branch. Source is EEPROM data words4066..4101 inclusive.
 * Output is IO+25952/116B, preserving all original unwritten bytes.
 * EEPROM temperature keys convert from unsigned32 to float32; offset bits
 * and lens-temperature selector copy unchanged. Data acquisition/units and
 * override-branch selection are separate platform responsibilities.
 */
struct NativeAfCalibrationInitialize {
 using B=std::span<uint8_t>;using R=std::span<const uint8_t>;
 static bool fromEeprom(B output,R source){
  if(output.size()!=116||source.size()!=144||NativeAfTuningBind::overlap(output,source))return false;
  auto word=[&](size_t off){uint32_t v;std::memcpy(&v,source.data()+off,4);return v;};
  uint32_t count=word(120);if(count>10)return false;
  auto put=[&](size_t off,const auto&v){std::memcpy(output.data()+off,&v,sizeof(v));};
  put(0,count);put(84,word(140));
  for(size_t i=0;i<count;++i){float temperature=float(word(i*12));put(4+i*8,temperature);put(8+i*8,word(i*12+8));}
  return true;
 }
};
}

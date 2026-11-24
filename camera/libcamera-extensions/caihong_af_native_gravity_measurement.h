/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_scene_measurement.h"
namespace libcamera::caihong {
/* Original gravity CDB70: preserve flag and vector bits, then FMUL/two
 * FMADD/FSQRT. Platform coordinate/unit/sample selection is separate.
 */
struct NativeGravityMeasurement {
 using P=NativeMonitorPublish;using S=NativeSceneMeasurement;
 static bool process(P::Bytes object){
  if(object.size()!=40)return false;
  float x=S::get(object,8),y=S::get(object,12),z=S::get(object,16);
  if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z))return false;
  float norm=x*x;norm=std::fma(y,y,norm);norm=std::fma(z,z,norm);
  norm=std::sqrt(norm);
  P::set(object,20,P::word(object,0));
  P::set(object,24,P::word(object,8));P::set(object,28,P::word(object,12));
  P::set(object,32,P::word(object,16));S::put(object,36,norm);return true;
 }
};
}

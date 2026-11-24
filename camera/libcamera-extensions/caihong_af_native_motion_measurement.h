/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_scene_measurement.h"
namespace libcamera::caihong {
/* Original data_manager_motion.cpp cd740/cd758/cd7a4. The diagnostic calls
 * the result gyroSqr, but the actual instruction is FSQRT after two FMADDs.
 * No averaging, filtering, selected sample or unit conversion is inferred. */
struct NativeMotionMeasurement {
 using P=NativeMonitorPublish;using S=NativeSceneMeasurement;
 static bool initialize(P::Bytes motion){if(motion.size()<P::MotionSize)return false;std::fill_n(motion.begin(),P::MotionSize,0);return true;}
 static bool prepare(P::Bytes motion,P::Read context){
  if(motion.size()<P::MotionSize||context.size()<0xda0)return false;
  std::copy_n(context.begin()+0xb10,656,motion.begin());return true;
 }
 static bool process(P::Bytes motion){
  if(motion.size()<P::MotionSize)return false;
  float x=S::get(motion,8),y=S::get(motion,0x88),z=S::get(motion,0x108);
  float norm=x*x;norm=std::fma(y,y,norm);norm=std::fma(z,z,norm);norm=std::sqrt(norm);
  P::set(motion,0x290,P::word(motion,0));P::set(motion,0x294,P::word(motion,8));
  P::set(motion,0x298,P::word(motion,0x88));P::set(motion,0x29c,P::word(motion,0x108));S::put(motion,0x2a0,norm);return true;
 }
};
}

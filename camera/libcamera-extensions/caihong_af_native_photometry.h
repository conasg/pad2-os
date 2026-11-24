/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_log10_double.h"
#include <cmath>
#include <span>
#include <cstring>
namespace libcamera::caihong {
/* Original exposure-index7F6E8 and CalFrameLuma599E8..59A90/592E0,
 * plus final59DF0clamp. Sources/calibration/selection remain explicit inputs.
 * Double logarithm/product then float conversion, F32adds and originalFMA.
 */
struct NativeAecPhotometry {
 static constexpr double Scale=std::bit_cast<double>(uint64_t(0x4053798180000000ull));
 static float add(float a,float b){
  // Compilers may commute FADD operands. ARM prioritises signalling NaNs,
  // then the first quiet NaN; retain the original diagnostic payload order.
  auto x=std::bit_cast<uint32_t>(a),y=std::bit_cast<uint32_t>(b);
  auto nan=[](uint32_t v){return(v&0x7fffffffu)>0x7f800000u;};
  if(nan(x)&&!(x&0x00400000u))return std::bit_cast<float>(x|0x00400000u);
  if(nan(y)&&!(y&0x00400000u))return std::bit_cast<float>(y|0x00400000u);
  if(nan(x))return a;if(nan(y))return b;
  return a+b;
 }
 static float scaledLog(float value){return float(NativeLog10Double::value(double(value))*Scale);}
 static float exposureIndex(float sensitivity,float reference,float origin){return add(origin,scaledLog(sensitivity/reference));}
 static bool resetFrame(std::span<uint8_t>context){
  if(context.size()!=88)return false;
  // CalFrameLuma595A4 calls this original virtual58A94 before each frame.
  // In that call path, the positive-prior-value smoothing gate stays false.
  constexpr uint32_t negativeOne=0xbf800000u;
  for(size_t at:{size_t(32),size_t(36),size_t(44),size_t(48),size_t(52),size_t(64),size_t(80)})
   std::memcpy(context.data()+at,&negativeOne,4);
  return true;
 }
 struct State {float bright,dark,previous;};
 struct Input {float mean,index,reference;uint32_t calibrationEnabled;float offset,blend;uint32_t overrideEnabled;float overrideValue;};
 static void update(State&s,const Input&i){
  float value=add(i.index,scaledLog(50.0f/i.mean));
  if(i.calibrationEnabled){value=add(value,scaledLog(i.reference));value=value-i.offset;}
  if(s.previous>0.0f&&i.blend>0.0f)value=std::fma(value-s.previous,i.blend,s.previous);
  if(i.overrideEnabled==1)value=i.overrideValue;
  s.bright=0.0f;s.dark=0.0f;s.previous=value;
 }
 static float clamp(float value){
  // OriginalFMAXwith+0 propagatesNaN, thenFMINNMwith1000 selects1000.
  if(std::isnan(value)||value>1000.0f)return 1000.0f;
  return value>0.0f?value:0.0f;
 }
};
}

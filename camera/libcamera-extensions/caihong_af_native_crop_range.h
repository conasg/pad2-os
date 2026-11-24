/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
namespace libcamera::caihong {
struct NativeAfInteger {
 static int32_t signed32(float v){if(std::isnan(v))return 0;if(double(v)>=2147483648.0)return INT32_MAX;if(double(v)<=-2147483648.0)return INT32_MIN;return int32_t(v);}
};
/* Original4733c. Rectangle/reference diagonals select/interpolate endpoint
 * pairs. Preserve both original FMA operations and integer wrap/truncation.
 * Optional temperature compensation is a stateful child called LOW then HIGH.
 */
struct NativeAfCropRange {
 struct Frame {
  uint32_t rectangleA,rectangleB,referenceA,referenceB;
  float lowerRatio,upperRatio;
  uint32_t upperLow,upperHigh,lowerLow,lowerHigh;
  uint32_t compensationEnabled,compensationDisabled;
 };
 template<class Backend>static std::optional<std::array<uint16_t,2>> evaluate(const Frame&f,Backend&b){
  float a=float(f.rectangleA),c=float(f.rectangleB),A=float(f.referenceA),B=float(f.referenceB);
  float numerator=std::sqrt(std::fma(c,c,a*a));
  float denominator=std::sqrt(std::fma(A,A,B*B));
  float ratio=numerator/denominator;
  std::array<uint16_t,2> out;
  if(!(ratio>=f.lowerRatio))out={uint16_t(f.lowerLow),uint16_t(f.lowerHigh)};
  else if(ratio>f.upperRatio)out={uint16_t(f.upperLow),uint16_t(f.upperHigh)};
  else{
   float part=ratio-f.lowerRatio,span=f.upperRatio-f.lowerRatio;
   float lowProduct=part*float(std::bit_cast<int32_t>(f.lowerLow-f.upperLow));
   float highProduct=part*float(std::bit_cast<int32_t>(f.lowerHigh-f.upperHigh));
   auto low=NativeAfInteger::signed32(lowProduct/span),high=NativeAfInteger::signed32(highProduct/span);
   out={uint16_t(f.lowerLow-uint32_t(low)),uint16_t(f.lowerHigh-uint32_t(high))};
  }
  if(f.compensationEnabled&&!f.compensationDisabled){
   auto low=b.compensate(out[0]);if(!low)return {};
   out[0]=uint16_t(*low);
   auto high=b.compensate(out[1]);if(!high)return {};
   out[1]=uint16_t(*high);
  }
  return out;
 }
};
} // namespace libcamera::caihong

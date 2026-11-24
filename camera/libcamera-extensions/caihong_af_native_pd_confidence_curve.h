/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_crop_range.h"
#include <span>
#include <cmath>
namespace libcamera::caihong {
/* Original C19D8: float noise coordinate and signed integer ordinate. Integer
 * endpoints pass through unchanged; interpolated results use native FCVTZS.
 * Caller supplies the selected tuning curve and gain-to-noise conversion.
 */
struct NativePdConfidenceCurve {
 struct Point {float coordinate; int32_t value;};
 static bool evaluate(float noise,std::span<const Point> points,int32_t &out){
  if(points.empty()||points.size()>512||!std::isfinite(noise))return false;
  for(size_t i=0;i<points.size();++i)
   if(!std::isfinite(points[i].coordinate)||
      (i&&!(points[i-1].coordinate<points[i].coordinate)))return false;
  int32_t value=points.front().value;
  if(noise>points.front().coordinate){
   value=points.back().value;
   if(noise<=points.back().coordinate){
    size_t i=1;while(noise>points[i].coordinate)++i;
    const auto &lo=points[i-1],&hi=points[i];
    float delta=float(hi.value)-float(lo.value);
    float position=noise-lo.coordinate;
    float interval=hi.coordinate-lo.coordinate;
    float interpolated=(delta*position)/interval+float(lo.value);
    value=NativeAfInteger::signed32(interpolated);
   }
  }
  out=value;return true;
 }
};
}

/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_crop_range.h"
#include <span>
namespace libcamera::caihong {
/* Original TemperatureOffset39278. This is lens-position arithmetic only,
 * never a temperature/charger/PMIC write. Table interpolation is float32.
 * The native comparison is signed16 even though the counter wraps as uint16.
 */
struct NativeAfTemperature {
 struct State {uint16_t changes;int16_t previousOffset;};
 struct Point {float temperature,offset;};
 struct Configuration {int16_t useLensTemperature,minimum,maximum;};
 struct Frame {int16_t lensTemperature,sensorTemperature;uint32_t position;};
 static bool valid(std::span<const Point> points){
  if(points.empty()||points.size()>63)return false;
  for(size_t i=0;i<points.size();++i)if(!std::isfinite(points[i].temperature)||(i&&!(points[i].temperature>points[i-1].temperature)))return false;
  return true;
 }
 static std::optional<uint32_t> apply(State&s,const Frame&f,const Configuration&c,std::span<const Point>points){
  int16_t temperature=c.useLensTemperature==1?f.lensTemperature:f.sensorTemperature;
  if(temperature<c.minimum||temperature>c.maximum)return f.position;
  if(!valid(points))return {};
  float x=float(temperature),offset;
  if(points.front().temperature>=x)offset=points.front().offset;
  else if(!(points.back().temperature>=x))offset=points.back().offset;
  else{
   size_t upper=1;while(points[upper].temperature<x)++upper;
   const auto&a=points[upper-1];const auto&b=points[upper];
   float delta=b.offset-a.offset,part=x-a.temperature,span=b.temperature-a.temperature;
   float product=part*delta;float scaled=product/span;offset=scaled+a.offset;
  }
  int32_t target=NativeAfInteger::signed32(offset);int16_t applied=s.previousOffset;
  if(int32_t(s.previousOffset)==target)s.changes=0;
  else{
   s.changes=uint16_t(s.changes+1);
   if(std::bit_cast<int16_t>(s.changes)>=5){s.changes=0;s.previousOffset=std::bit_cast<int16_t>(uint16_t(target));applied=s.previousOffset;}
  }
  return f.position+uint32_t(int32_t(applied));
 }
};
} // namespace libcamera::caihong

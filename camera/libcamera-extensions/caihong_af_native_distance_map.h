/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_temperature.h"
#include "caihong_af_native_tuning_bind.h"
namespace libcamera::caihong {
/* Original Dist2Pos7E680, including7BE14 and Dist2Shift7CF14.
 * The caller supplies original tuning/OTP calibration and focal length already
 * stored in the utility object. This does not supply missing calibration.
 */
struct NativeAfDistanceMap {
 struct Point {int32_t distance,position;};
 struct Calibration {float distance,position;};
 using B=std::span<uint8_t>;
 static float shift(float focal,float distance){return focal<=distance?(focal*focal)/(distance-focal):focal;}
 static bool calculate(B object,std::span<const Point> curve,std::span<const Calibration> otp,
                       uint32_t useOtp,float distance,int32_t far,int32_t near,uint32_t &out){
  if(object.size()!=144||curve.size()!=12||otp.size()>9||!std::isfinite(distance)||far>near)return false;
  auto overlap=[&](auto input){return NativeAfTuningBind::overlap(object,{reinterpret_cast<const uint8_t*>(input.data()),input.size_bytes()});};
  if(overlap(curve)||overlap(otp))return false;
  float focal;std::memcpy(&focal,object.data()+140,4);
  if(!std::isfinite(focal)||focal<=0)return false;
  for(size_t i=0;i<12;++i)if(float(curve[i].distance)<=focal||(i&&curve[i].distance<=curve[i-1].distance)||
      (i&&curve[i].position==curve[i-1].position))return false;
  if(useOtp==1){
   if(otp.size()<2)return false;
   for(size_t i=0;i<otp.size();++i)if(!std::isfinite(otp[i].distance)||!std::isfinite(otp[i].position)||
      otp[i].distance*10.f<=focal||(i&&otp[i].distance<=otp[i-1].distance))return false;
  }
  std::array<uint8_t,144> next;std::copy(object.begin(),object.end(),next.begin());
  auto put=[&](size_t at,auto value){std::memcpy(next.data()+at,&value,sizeof(value));};
  for(size_t i=0;i<12;++i){put(4*i,curve[i].distance);put(48+4*i,curve[i].position);}
  int32_t lowerDistance,upperDistance,lowerPosition,upperPosition;
  if(useOtp==1){
   size_t lower=0;const float query=std::fmax(distance*.1f,1.f);
   for(size_t i=1;i+1<otp.size();++i)if(query>otp[lower+1].distance)lower=i;
   lowerDistance=NativeAfInteger::signed32(otp[lower].distance*10.f);
   upperDistance=NativeAfInteger::signed32(otp[lower+1].distance*10.f);
   lowerPosition=NativeAfInteger::signed32(otp[lower].position);
   upperPosition=NativeAfInteger::signed32(otp[lower+1].position);
  }else{
   size_t lower=10;
   for(size_t i=0;i<10;++i)if(float(curve[i].distance)<=distance&&float(curve[i+1].distance)>distance){lower=i;break;}
   lowerDistance=curve[lower].distance;upperDistance=curve[lower+1].distance;
   lowerPosition=curve[lower].position;upperPosition=curve[lower+1].position;
  }
  put(116,lowerPosition);put(120,upperPosition);put(128,lowerDistance);put(132,upperDistance);
  const float first=shift(focal,float(lowerDistance)),last=shift(focal,float(upperDistance));
  const int32_t delta=std::bit_cast<int32_t>(uint32_t(upperPosition)-uint32_t(lowerPosition));
  const float slope=(last-first)/float(delta);
  const float proposed=shift(focal,distance);
  const float current=proposed>=0?proposed:0.f;
  const float value=(current-last)/slope+float(upperPosition);
  float bounded=float(far);
  if(value>=bounded){bounded=value;if(value>float(near))bounded=float(near);}
  const double rounded=double(bounded)+(bounded<0?-.5:.5);
  const int32_t result=std::isnan(rounded)?0:rounded>=2147483648.0?INT32_MAX:rounded<=-2147483648.0?INT32_MIN:int32_t(rounded);
  std::copy(next.begin(),next.end(),object.begin());out=uint32_t(result);return true;
 }
};
}

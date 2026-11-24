/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_arbitration_data.h"
#include "caihong_af_native_context_initialize.h"
#include "caihong_af_native_tuning_bind.h"
#include "caihong_af_native_monitor_primitives.h"
#include <cmath>
#include <bit>
namespace libcamera::caihong {
/* Original44EBC arbitration construction with B2698/C04C8selected watchers.
 * Caller resolves the selected depth/AEC/motion tuning and fine-table reference
 * explicitly. No pointer dereference/original code or platform selection here.
 * Finite thresholds only; invalid inputs reject before any output mutation.
 */
struct NativeAfArbitrationInitialize {
 using B=std::span<uint8_t>;using R=std::span<const uint8_t>;
 template<class T>static T get(R b,size_t at){T v;std::memcpy(&v,b.data()+at,sizeof(v));return v;}
 template<class T>static void put(B b,size_t at,T v){std::memcpy(b.data()+at,&v,sizeof(v));}
 static void filter(B b,R config,size_t base,uint32_t polarity,float threshold){
  NativeAfMonitorPrimitives::filter(b,true);put(b,64,threshold);put(b,68,get<uint32_t>(config,base+4));b[72]=uint8_t(get<uint32_t>(config,base+8));put(b,76,polarity);put(b,80,get<uint32_t>(config,base+12));put(b,84,get<uint32_t>(config,base+20));
 }
 static float positive(R context,size_t at){auto v=get<int32_t>(context,at);return float(v<0?0:v);}
 static bool initialize(B b,B context,uint64_t manager,R depth,R aec,R motion,int32_t reference){
  if(b.size()!=2408)return false;
  float first=0,third=0;
  if(manager){
   if(context.size()!=NativeAfContextInitialize::Size||depth.size()!=240||aec.size()!=96||motion.size()!=96)return false;
   if(NativeAfTuningBind::overlap(b,context))return false;
   for(R config:{depth,aec,motion})if(NativeAfTuningBind::overlap(b,config)||NativeAfTuningBind::overlap(context,config))return false;
   for(size_t at:{44u,68u,92u,148u,172u,196u})if(!std::isfinite(get<float>(depth,at)))return false;
   for(size_t at:{44u,68u})if(!std::isfinite(get<float>(aec,at)))return false;
   for(size_t at:{48u,72u})if(!std::isfinite(get<float>(motion,at)))return false;
   bool override=get<uint32_t>(context,1076)&&(get<uint32_t>(context,13276)||get<uint32_t>(context,1420));
   if(get<uint32_t>(context,560)&&reference<int32_t(get<uint16_t>(context,14194))){
    float adjustment=get<float>(context,564);if(!std::isfinite(adjustment))return false;
    float difference=get<float>(depth,44)-adjustment;if(!std::isfinite(difference))return false;first=difference>0?difference:0.0f;
   }else first=override?positive(context,1084):get<float>(depth,44);
   third=override?positive(context,1088):get<float>(depth,92);
  }
  for(size_t i=0;i<2408;++i)if(native_arbitration_detail::Mask[i])b[i]=native_arbitration_detail::Values[i];
  if(!manager)return true;
  put(b,2400,manager);
  auto d=b.subspan(40,1360);std::fill_n(d.begin(),1040,0);put(d,1328,uint16_t(0));put(d,1332,uint32_t(1));put(d,1336,uint64_t(0));std::fill_n(d.begin()+1344,16,0);
  filter(d.subspan(1136,96),depth,44,1,first);filter(d.subspan(1040,96),depth,68,1,get<float>(depth,68));filter(d.subspan(1232,96),depth,92,1,third);put(context,164,uint32_t(0));
  auto t=b.subspan(1400,432);std::fill_n(t.begin(),6,0);std::fill_n(t.begin()+8,16,0);std::fill_n(t.begin()+312,100,0);put(t,412,uint32_t(0));put(t,416,uint32_t(0));put(t,420,uint16_t(0));put(t,424,uint32_t(0));
  for(size_t i=0;i<3;++i)filter(t.subspan(24+96*i,96),depth,148+24*i,1,get<float>(depth,148+24*i));
  std::fill_n(b.begin(),20,0);put(b,1828,uint32_t(0));
  auto a=b.subspan(1856,216);std::fill(a.begin(),a.end(),0);put(a,16,uint32_t(1));put(a,20,uint32_t(1));filter(a.subspan(24,96),aec,44,0,get<float>(aec,44));filter(a.subspan(120,96),aec,68,1,get<float>(aec,68));
  auto m=b.subspan(2072,228);std::fill(m.begin(),m.end(),0);filter(m.subspan(0,96),motion,72,0,get<float>(motion,72));filter(m.subspan(96,96),motion,48,1,get<float>(motion,48));
  NativeAfMonitorPrimitives::roi(b.subspan(2300,76));return true;
 }
};
}

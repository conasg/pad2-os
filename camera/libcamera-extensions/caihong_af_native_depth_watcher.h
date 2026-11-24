/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_tof_watcher.h"
#include <span>
namespace libcamera::caihong {
/* Original B963C/B98EC depth history and confidence helpers. */
struct NativeDepthWatcher {
 struct Record {int32_t defocus;uint32_t unused4,confidence,unused12;uint16_t position,unused18;};
 struct State {std::array<Record,50>history;int32_t index;uint32_t stableCount,accepted;uint16_t confidenceCount;};
 struct Configuration {uint8_t lookback,spread,stableFrames;uint32_t confidenceFrames,modeFrames;};
 static std::optional<bool> stable(State&s,const Configuration&c){
  if(s.index<0||s.index>=50||c.lookback>50)return std::nullopt;
  NativeTofWatcher::State proxy{};proxy.index=s.index;proxy.stableCount=s.stableCount;
  for(size_t i=0;i<50;++i)proxy.history[i]=uint16_t(s.history[i].defocus);
  NativeTofWatcher::Configuration cfg{};cfg.lookback=c.lookback;cfg.spread=c.spread;cfg.stableFrames=c.stableFrames;
  bool result=NativeTofWatcher::stable(proxy,cfg);s.stableCount=proxy.stableCount;return result;
 }
 static std::optional<float> scale(int32_t minimum,int32_t maximum,int32_t defocus,int16_t current,std::span<const std::array<float,2>> points){
  if(points.empty())return std::nullopt;
  for(size_t i=0;i<points.size();++i)if(!std::isfinite(points[i][0])||!std::isfinite(points[i][1])||(i&&points[i][0]<=points[i-1][0]))return std::nullopt;
  int32_t sum=std::bit_cast<int32_t>(uint32_t(defocus)+uint32_t(int32_t(current)));
  float ratio=minimum!=maximum&&maximum!=sum?std::fabs((float(maximum)-float(sum))/(float(maximum)-float(minimum))):0.f;
  ratio=std::fmin(std::fmax(ratio,0.f),1.f);
  if(ratio<=points.front()[0])return points.front()[1];
  if(ratio>=points.back()[0])return points.back()[1];
  size_t i=1;while(ratio>points[i][0])++i;
  float product=(ratio-points[i-1][0])*(points[i][1]-points[i-1][1]);
  return product/(points[i][0]-points[i-1][0])+points[i-1][1];
 }
 static std::optional<uint32_t> oscillation(State&s,float motion,float threshold,int32_t stepThreshold,uint32_t prior,uint32_t&flips,uint32_t&quiet){
  if(s.index<0||s.index>=50)return std::nullopt;
  if(std::fabs(motion)>threshold){flips=quiet=0;return 0;}
  if(s.index<3)return 0;
  const auto&now=s.history[size_t(s.index)];const auto&previous=s.history[size_t(s.index-1)];
  uint16_t delta=now.position>previous.position?uint16_t(now.position-previous.position):uint16_t(previous.position-now.position);
  int16_t current=std::bit_cast<int16_t>(uint16_t(now.defocus));
  if(!current){uint32_t before=quiet;quiet=before+1u;if(std::bit_cast<int32_t>(before)>=2){flips=0;quiet=before;return 0;}}
  uint16_t last=uint16_t(previous.defocus);int16_t before=std::bit_cast<int16_t>(last?last:uint16_t(s.history[size_t(s.index-2)].defocus));
  if(int32_t(before)*int32_t(current)<0){if(stepThreshold<int32_t(std::bit_cast<int16_t>(delta))){++flips;quiet=0;}}
  else if(std::bit_cast<int32_t>(quiet)>1)flips=quiet=0;else ++quiet;
  return std::bit_cast<int32_t>(flips)>1?1u:prior;
 }
 static std::optional<bool> inconsistent(const State&s,int32_t minimum,int32_t maximum){
  if(s.index<0||s.index>=50)return std::nullopt;
  std::array<uint16_t,10>values{};uint64_t sum=0;unsigned invalid=0;
  for(int i=0;i<10;++i){int at=s.index-i;if(at<0)at+=50;const auto&r=s.history[size_t(at)];
   int32_t absolute=r.defocus<0?std::bit_cast<int32_t>(0u-uint32_t(r.defocus)):r.defocus;
   int32_t position=std::bit_cast<int32_t>(uint32_t(r.defocus)+uint32_t(r.position));
   if(absolute>maximum||position>maximum||position<minimum)++invalid;
   values[size_t(i)]=uint16_t(uint16_t(r.defocus)+r.position);sum+=values[size_t(i)];
  }
  uint64_t mean=sum/10;std::array<float,2>squares{},totals{};std::array<unsigned,2>counts{};
  for(uint16_t value:values){unsigned group=value>=mean;uint32_t square=uint32_t(value)*uint32_t(value);squares[group]+=float(std::bit_cast<int32_t>(square));totals[group]+=float(value);++counts[group];}
  std::array<float,2>variance{};
  for(unsigned i=0;i<2;++i){float average=counts[i]?totals[i]/float(counts[i]):0.f;float square=counts[i]?squares[i]/float(counts[i]):0.f;variance[i]=average!=0?std::fma(-average,average,square):average;}
  return float(invalid)*0.1f>0.2f||std::fmax(variance[0],variance[1])>100.f;
 }
 static bool confidence(State&s,const Configuration&c,uint32_t mode){
  NativeTofWatcher::State proxy{};proxy.confidenceCount=s.confidenceCount;
  NativeTofWatcher::Configuration cfg{};cfg.confidenceFrames=c.confidenceFrames;cfg.modeFrames=c.modeFrames;
  bool result=NativeTofWatcher::confidence(proxy,cfg,mode,s.accepted!=0,false);s.confidenceCount=proxy.confidenceCount;return result;
 }
};
} // namespace libcamera::caihong

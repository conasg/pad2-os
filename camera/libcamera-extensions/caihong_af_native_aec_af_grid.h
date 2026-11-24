/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_aec_grid_reduce.h"
#include <bit>
#include <cmath>
namespace libcamera::caihong {
/* Y-grid output of original custom AEC4F708 only. Channel slots retain native
 * order0..3. Does not implement its diagnostic ratios/means, crop masks, adapter
 * publication, configuration selection, or Linux raw-statistic acquisition.
 */
struct NativeAecAfGrid {
 struct Cell{std::array<uint32_t,4>sum,saturatedSum;std::array<uint16_t,4>count,saturatedCount;};
 struct Configuration{uint32_t width,height,windowWidth,windowHeight,bitDepth,format;std::array<float,3>weights;float brightThreshold,thresholdDivider;};
 static float signedFloat(uint32_t value){return float(std::bit_cast<int32_t>(value));}
 static uint32_t half(uint32_t a,uint32_t b){return uint32_t((uint64_t(a)+b)>>1);}
 static bool produce(std::span<const Cell>cells,const Configuration&c,std::array<float,256>&out,std::span<float>samples={}){
  if(!samples.empty()){
   if(samples.size()!=cells.size())return false;
   auto overlap=[](const void*a,size_t n,const void*b,size_t m){auto x=reinterpret_cast<uintptr_t>(a),y=reinterpret_cast<uintptr_t>(b);return x<=y?y-x<n:x-y<m;};
   if(overlap(samples.data(),samples.size_bytes(),cells.data(),cells.size_bytes())||
      overlap(samples.data(),samples.size_bytes(),&c,sizeof(c))||overlap(samples.data(),samples.size_bytes(),out.data(),sizeof(out)))return false;
  }
  if(!NativeAecAfGridReduce::dimensions(c.width,c.height)||cells.size()!=c.width*c.height||cells.size()>3072||c.format>3||c.bitDepth<8||c.bitDepth>18||!c.windowWidth||!c.windowHeight||c.windowWidth>1024||c.windowHeight>1024)return false;
  uint32_t pixels=c.windowWidth*c.windowHeight,quarter=pixels>>2;if(!quarter)return false;
  if(!std::isfinite(c.brightThreshold)||c.brightThreshold<0||!std::isfinite(c.thresholdDivider)||c.thresholdDivider<=0)return false;
  for(float weight:c.weights)if(!std::isfinite(weight)||weight<0||weight>16)return false;
  // Original format1 rejects a negative normal green average before the grid
  // store. Restrict this API to its finite nonnegative domain; no partial-output
  // equivalence is claimed for native error paths or zero green sample count.
  if(c.format==1)for(const auto&cell:cells)if(std::bit_cast<int32_t>(cell.sum[1]+cell.sum[2])<0||uint32_t(cell.count[1])+cell.count[2]==0)return false;
  std::array<float,256>next{};float scale=float(uint32_t(1)<<(c.bitDepth-8));float cap=c.brightThreshold/c.thresholdDivider;
  for(size_t i=0;i<cells.size();i+=4){std::array<float,4>lanes{};
   for(size_t lane=0;lane<4;++lane){const auto&s=cells[i+lane];float value=0;
    if(c.format==0)value=signedFloat(s.sum[2]+s.saturatedSum[2])/float(quarter);
    else if(c.format==1){float r=signedFloat(s.sum[0]+s.saturatedSum[0])*c.weights[0];float g=float((s.sum[1]+s.sum[2]+s.saturatedSum[1]+s.saturatedSum[2])>>1)*c.weights[1];float b=signedFloat(s.sum[3]+s.saturatedSum[3])*c.weights[2];value=((r+g)+b)/float(quarter);}
    else if(c.format==2)value=float(s.sum[2]+s.saturatedSum[2]);
    else {float r=float(s.sum[0]+s.saturatedSum[0])*c.weights[0];float b=float(s.sum[3]+s.saturatedSum[3])*c.weights[2];float g=float(half(s.sum[1]+s.saturatedSum[1],s.sum[2]+s.saturatedSum[2]))*c.weights[1];value=r+(b+g);}
    value=value/scale;lanes[lane]=std::fmin(value,cap);
    if(!samples.empty())samples[i+lane]=lanes[lane];
   }
   if(!NativeAecAfGridReduce::accumulate4(next,c.width,c.height,uint32_t(i),lanes))return false;
  }
  if(!NativeAecAfGridReduce::normalize(next,c.width,c.height))return false;out=next;return true;
 }
};
}

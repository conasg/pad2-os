/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cstdint>
#include <span>
namespace libcamera::caihong {
/* Original CamX TitanStatsParser::ParseBFStatsBuffer, b2f9d0 in the pinned
 * SM8650 library. Parser presence does not establish active hardware selection. */
struct NativeBfParser {
 static constexpr size_t Capacity=180;
 struct Channel{std::array<uint64_t,Capacity>sum,sharpness;std::array<uint32_t,Capacity>count;};
 struct State{uint64_t frame;std::array<Channel,3>channels;std::array<uint32_t,Capacity>order,type;uint32_t regions;};
 static bool parse(State&s,std::span<const uint64_t>words,uint32_t records,uint32_t hardwareVersion){
  if(records>=Capacity||s.regions>Capacity)return false;
  bool header=(hardwareVersion>>11)<0x81;size_t first=header?1:0;
  if(words.size()<first+size_t(records)*4)return false;
  for(size_t i=0;i<records;++i)if(uint8_t(words[first+i*4+1]>>54)>=Capacity)return false;
  State next=s;bool accumulate=s.regions!=0;uint32_t count=s.regions;
  if(!accumulate)next.frame=header?words[0]:0;
  for(size_t i=0;i<records;++i){const auto*w=words.data()+first+i*4;uint32_t region=uint8_t(w[1]>>54);
   uint64_t horizontalSum=w[0]&0x1fffffffffull,verticalSum=w[2]&0x1fffffffffull,horizontalSharpness=w[1]&0xffffffffffull,verticalSharpness=w[3]&0xffffffffffull;
   uint32_t horizontalCount=uint32_t(w[0]>>39)&0x7fffff,verticalCount=uint32_t(w[2]>>39)&0x7fffff;
   auto&h=next.channels[0];auto&v=next.channels[2];
   if(accumulate){if(!h.sum[region]){if(count>=Capacity)return false;next.order[count++]=region;}h.sum[region]+=horizontalSum;h.sharpness[region]+=horizontalSharpness;h.count[region]+=horizontalCount;v.sum[region]+=verticalSum;v.sharpness[region]+=verticalSharpness;v.count[region]+=verticalCount;}
   else {next.order[i]=region;h.sum[region]=horizontalSum;h.sharpness[region]=horizontalSharpness;h.count[region]=horizontalCount;v.sum[region]=verticalSum;v.sharpness[region]=verticalSharpness;v.count[region]=verticalCount;}
   next.type[region]=uint32_t(w[0]>>63);
  }
  next.regions=accumulate?count:records;s=next;return true;
 }
};
} // namespace libcamera::caihong

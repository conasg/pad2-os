/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cstdint>
#include <span>
namespace libcamera::caihong {
/* Original CamX ParseCAFStatsFlexiGridBuffer b30030, with explicit input bounds.
 * Total columns precede the call; successive stripes fill adjacent columns.
 * The original leaves H2 arrays untouched. No active-mode selection is inferred. */
struct NativeCafGridParser {
 static constexpr size_t Capacity=48*48;
 struct Channel{std::array<uint64_t,Capacity>sum,sharpness;std::array<uint32_t,Capacity>count;};
 struct State{std::array<Channel,3>channels;std::array<uint32_t,Capacity>order,width,height;uint32_t regions,columns,rows;};
 static bool parse(State&s,std::span<const uint64_t>words,uint32_t columns,uint32_t rows,std::span<const uint32_t>widths,std::span<const uint32_t>heights){
  if(columns>48||rows>48||s.columns>48||s.regions>Capacity||(s.regions&&!s.rows))return false;
  uint32_t preceding=s.regions?s.regions/s.rows:0;
  if(preceding>48||preceding+columns>s.columns||widths.size()<columns||heights.size()<rows||words.size()<size_t(columns)*rows*4||s.regions+columns*rows>Capacity)return false;
  State next=s;
  for(uint32_t y=0;y<rows;++y)for(uint32_t x=0;x<columns;++x){uint32_t at=preceding+x+y*s.columns;if(at>=Capacity)return false;const auto*w=words.data()+4*(x+y*columns);
   auto&h=next.channels[0];auto&v=next.channels[2];h.count[at]=uint32_t(w[0]>>39)&0x7fffff;h.sum[at]=w[0]&0x1fffffffffull;h.sharpness[at]=w[1]&0xffffffffffull;v.count[at]=uint32_t(w[2]>>39)&0x7fffff;v.sum[at]=w[2]&0x1fffffffffull;v.sharpness[at]=w[3]&0xffffffffffull;next.order[at]=at;next.width[at]=widths[x];next.height[at]=heights[y];
  }
  if(!s.regions)next.rows=rows;
  next.regions+=columns*rows;s=next;return true;
 }
};
} // namespace libcamera::caihong

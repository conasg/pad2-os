/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_caf_registers.h"
#include <algorithm>
#include <span>
namespace libcamera::caihong {
/* Original 73500 command order. A passive owned plan, never a device writer.
 * DMI offsets use DWORD units until converted for the packet-builder callback. */
struct NativeCafCommands {
 struct Range { uint32_t address, count, firstWord; };
 static constexpr std::array<Range,13> ranges{{
  {0xc658,3,0},{0xc668,2,3},{0xc670,9,5},{0xc694,5,14},
  {0xc6f0,2,37},{0xc6a8,1,19},{0xc6ac,5,20},{0xc6c0,5,25},
  {0xc6d4,2,30},{0xc6dc,1,32},{0xc6e0,2,33},{0xc6e8,2,35},{0xc6f8,2,39}
 }};
 struct Tables {
  std::array<uint8_t,128> gamma;
  std::array<uint8_t,432> roi;
  std::array<uint8_t,192> widths, heights;
 };
 struct Transfer { uint32_t selector, byteOffset, length; };
 struct Plan {
  NativeCafRegisters::Registers registers;
  std::array<uint32_t,8> offsetAndLength;
  std::array<Transfer,3> transfers;
  uint32_t transferCount;
  std::array<uint8_t,944> tableBytes;
  std::array<bool,944> written;
  uint32_t baseDword;
 };
 static bool prepare(const NativeCafRegisters::Registers &registers,
                     const Tables &tables, uint32_t base, uint32_t stripe,
                     uint32_t gammaEnable, uint32_t mode, Plan &output) {
  uint64_t first=uint64_t(base)+uint64_t(stripe)*236;
  // Production bounds also prohibit overflow of the complete reserved block.
  if (first+236 > UINT32_MAX/4u) return false;
  Plan p{};p.registers=registers;p.baseDword=uint32_t(first);
  p.offsetAndLength={uint32_t(first),128,uint32_t(first+32),432,
                     uint32_t(first+140),192,uint32_t(first+188),192};
  auto copy=[&](const auto &source,unsigned at,unsigned selector){
   std::copy(source.begin(),source.end(),p.tableBytes.begin()+at);
   std::fill_n(p.written.begin()+at,source.size(),true);
   p.transfers[p.transferCount++]={selector,uint32_t(first*4+at),uint32_t(source.size())};
  };
  if(gammaEnable==1)copy(tables.gamma,0,1);
  if(mode==1)copy(tables.roi,128,2);
  else if(mode==0){copy(tables.widths,560,3);copy(tables.heights,752,4);}
  output=p;return true;
 }
 static bool copyTables(const Plan &plan,std::span<uint8_t> destination){
  size_t base=size_t(plan.baseDword)*4;
  if(base>destination.size()||destination.size()-base<plan.tableBytes.size())return false;
  for(size_t i=0;i<plan.tableBytes.size();++i)if(plan.written[i])destination[base+i]=plan.tableBytes[i];
  return true;
 }
};
} // namespace libcamera::caihong

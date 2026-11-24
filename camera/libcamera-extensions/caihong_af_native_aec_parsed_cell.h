/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_aec_af_grid.h"
namespace libcamera::caihong {
/* Original CamX CAECInterfaceHandler::process 20DBB38..20DBE70,
 * non-null parsed record path only. Parsed slots0,1,2,3 map to native
 * descriptor slots0,3,1,2. Original hardware DMA decoding is upstream.
 * Counts/subtraction and sums/products deliberately retain native wrap.
 */
struct NativeAecParsedCell {
 static uint16_t u16(std::span<const uint8_t>b,size_t p){return uint16_t(b[p])|uint16_t(b[p+1])<<8;}
 static uint32_t u32(std::span<const uint8_t>b,size_t p){return uint32_t(b[p])|uint32_t(b[p+1])<<8|uint32_t(b[p+2])<<16|uint32_t(b[p+3])<<24;}
 static bool convert(std::span<const uint8_t>record,bool saturatedInfo,uint32_t quarterPixels,
                     const std::array<uint32_t,4>&thresholds,NativeAecAfGrid::Cell&out){
  if(record.size()!=(saturatedInfo?112u:56u)||quarterPixels>0x3fffffffu)return false;
  NativeAecAfGrid::Cell next{};
  constexpr std::array<unsigned,4>source{0,2,3,1};
  for(unsigned channel=0;channel<4;++channel){
   const unsigned j=source[channel];
   // Android loads64-bit sums then stores only their low32bits.
   next.sum[channel]=u32(record,8*j);
   next.count[channel]=u16(record,40+2*j);
   if(saturatedInfo){next.saturatedSum[channel]=u32(record,56+8*j);next.saturatedCount[channel]=u16(record,96+2*j);}
   else {next.saturatedCount[channel]=uint16_t(quarterPixels-next.count[channel]);next.saturatedSum[channel]=thresholds[channel]*uint32_t(next.saturatedCount[channel]);}
  }
  out=next;return true;
 }
};
}

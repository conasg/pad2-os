/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
namespace libcamera::caihong {
/* Original TitanStatsParser AECBE loop B38814..B3895C, one80-byte DMA
 * cell to112-byte parsed record. Selection/programming is a separate contract.
 * Packed64-bit words contain34sum bits and a16-bit count at bit48.
 * The double multiplier is the exact promotion of the original float config.
 * Preserve parsed padding; it is not defined by the original decoder.
 */
struct NativeAecBeDma {
 static uint64_t le64(std::span<const uint8_t>b,size_t at){uint64_t v=0;for(unsigned i=0;i<8;++i)v|=uint64_t(b[at+i])<<(8*i);return v;}
 template<class T>static void store(std::array<uint8_t,112>&b,size_t at,T v){for(unsigned i=0;i<sizeof(T);++i)b[at+i]=uint8_t(v>>(8*i));}
 static bool decode(std::span<const uint8_t>raw,float scale,std::array<uint8_t,112>&out){
  if(raw.size()!=80||!std::isfinite(scale)||scale<0||scale>1000000.0f)return false;
  auto next=out;constexpr std::array<unsigned,5>source{0,3,1,2,4};
  for(unsigned half=0;half<2;++half)for(unsigned channel=0;channel<5;++channel){
   uint64_t word=le64(raw,40*half+8*source[channel]);double value=double(word&0x3ffffffffULL)*double(scale);
   store(next,56*half+8*channel,uint64_t(value));store(next,56*half+40+2*channel,uint16_t(word>>48));
  }
  out=next;return true;
 }
};
}

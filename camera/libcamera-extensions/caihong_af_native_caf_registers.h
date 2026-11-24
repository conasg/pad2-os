/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace libcamera::caihong {
/* Recovered from pinned libisphwsetting 74E10/74380/74940. This only packs
 * caller-owned data: it neither selects tuning nor writes device registers. */
struct NativeCafRegisters {
 using Registers = std::array<uint32_t, 41>;
 struct Iir { uint32_t enable; std::array<float,10> coefficients; uint8_t firstOrder, secondOrder; };
 struct Coring { uint32_t threshold; std::array<uint32_t,17> table; uint32_t gain; };
 struct Config {
  uint32_t enable, bank, gammaEnable, mode;
  uint32_t lumaUpdate, lumaMode, inputChannel, greenChannel;
  std::array<float,3> luma;
  uint32_t firEnable; std::array<int32_t,13> fir;
  Iir horizontal, vertical;
  int16_t horizontalShift, verticalShift;
  uint16_t horizontalSelector, verticalSelector;
  uint32_t verticalConfig;
  Coring horizontalCoring, verticalCoring;
  uint32_t camifLeft, camifTop, camifRight, camifBottom;
  uint32_t activeX, activeY, activeWidth, activeHeight;
  uint32_t scaleEnable, scalePhase;
  float scaleValue;
  uint32_t gridX, gridY, gridColumns, gridRows;
 };
 static bool rounded(float input, float scale, int32_t &result) {
  float product = input * scale;
  float adjusted = product + (product <= 0.0f ? -0.5f : 0.5f);
  if (!std::isfinite(adjusted) || double(adjusted) <= double(std::numeric_limits<int32_t>::min()) ||
      double(adjusted) > double(std::numeric_limits<int32_t>::max())) return false;
  result = static_cast<int32_t>(adjusted); return true;
 }
 static bool pack(const Config &c, Registers &output) {
  if (c.camifRight < c.camifLeft || c.camifBottom < c.camifTop ||
      c.camifRight-c.camifLeft == UINT32_MAX || c.camifBottom-c.camifTop == UINT32_MAX ||
      !c.activeWidth || !c.activeHeight ||
      !std::isfinite(c.scaleValue) || c.scaleValue < 0 || double(c.scaleValue) >= 4294967296.0 ||
      (!c.mode && (!c.gridColumns || !c.gridRows))) return false;
  Registers r{};
  r[0] = r[1] = c.bank & 1;
  r[2] = (c.enable & 1) | ((c.gammaEnable & 1)<<9) | ((c.mode & 1)<<24);
  if (c.lumaUpdate == 1) {
   if (c.lumaMode == 1) {
    const float factor = c.greenChannel == 1 ? 1.999f : 1.0f;
    std::array<int32_t,3> q;
    for (unsigned i=0; i<3; ++i) if (!rounded(factor*c.luma[i],2048.0f,q[i])) return false;
    r[2] |= 0x1000;
    r[3] = (uint32_t(q[0])&0xfff) | ((uint32_t(q[1])&0xfff)<<16);
    r[4] = uint32_t(q[2])&0xfff;
   } else if (c.lumaMode == 0 && c.inputChannel == 1) {
    r[2] |= 0x1000; r[3] = 0x0fec0000;
   }
  }
  if (c.vertical.enable == 1) r[32] = c.verticalConfig & 3;
  if (c.firEnable == 1) {
   r[2] |= 0x10000;
   for (unsigned i=0; i<13; ++i) {
    if (c.fir[i] == std::numeric_limits<int32_t>::min()) return false;
    const unsigned word = i==12 ? 8 : 5+i/4;
    const unsigned shift = i==12 ? 24 : 8*(i%4);
    r[word] |= (uint32_t(c.fir[i])&63)<<shift;
   }
  }
  auto iir = [&](const Iir &input, unsigned base, unsigned flag, unsigned enableBit) {
   if (input.enable != 1) return true;
   r[2] |= 1u<<enableBit;
   r[flag] = (input.firstOrder&1) | ((input.secondOrder&1)<<1);
   constexpr std::array<unsigned,10> halfword{0,1,3,2,5,4,7,6,9,8};
   for (unsigned i=0; i<10; ++i) {
    int32_t value;
    if (!rounded(input.coefficients[i],16384.0f,value)) return false;
    r[base+halfword[i]/2] |= (uint32_t(value)&0xffff)<<(16*(halfword[i]%2));
   }
   return true;
  };
  if (!iir(c.horizontal,9,39,17) || !iir(c.vertical,14,40,21)) return false;
  r[19] = (c.horizontalSelector&15) | ((uint32_t(c.verticalSelector)&15)<<4) |
          ((uint32_t(uint16_t(c.horizontalShift))&7)<<8) | ((uint32_t(uint16_t(c.verticalShift))&7)<<12);
  auto coring = [&](const Coring &input, unsigned base) {
   r[base] = input.threshold&0x1ffff;
   for (unsigned i=0; i<17; ++i) r[base+1+i/5] |= (input.table[i]&31)<<(6*(i%5));
  };
  coring(c.horizontalCoring,20); coring(c.verticalCoring,25);
  r[30] = c.horizontalCoring.gain&0x3ff; r[31] = c.verticalCoring.gain&0x3ff;
  r[37] = (c.activeX&0x3fff) | ((c.activeY&0x3fff)<<16);
  r[38] = ((c.activeWidth-1)&0x3fff) | (((c.activeHeight-1)&0x3fff)<<16);
  r[2] |= (c.scaleEnable&1)<<22;
  r[33] = uint32_t(uint16_t(c.scalePhase))<<18;
  r[34] = uint32_t(c.scaleValue)&0xfff;
  if (!c.mode) {
   r[35] = (c.gridX&0x3fff) | (((c.gridColumns-1)&63)<<16);
   r[36] = (c.gridY&0x1fff) | (((c.gridRows-1)&63)<<16);
  }
  output=r; return true;
 }
};
} // namespace libcamera::caihong

/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
namespace libcamera::caihong {
/* Original Titan680 DA3200 register packing only; never accesses hardware.
 * Register address selection, capability, image geometry, DMA ownership and
 * frame boundary must be qualified independently before any device use.
 */
struct NativeAecBeRegisters {
 struct Configuration {
  uint32_t columns,rows,x,y,region64,region68;
  std::array<uint32_t,4>thresholds;
  std::array<float,3>weights;
  uint32_t bit76,offset16,enable,selector;
 };
 static uint32_t field(uint32_t old,uint32_t value,unsigned shift,unsigned width){uint32_t mask=((uint32_t(1)<<width)-1)<<shift;return (old&~mask)|((value<<shift)&mask);}
 static bool pack(const Configuration&c,std::array<uint32_t,18>&out){
  if(!c.columns||c.columns>64||!c.rows||c.rows>64||c.x>0x3fff||c.y>0x3fff||!c.region64||c.region64>512||!c.region68||c.region68>512||c.offset16>0x3ffff)return false;
  for(float weight:c.weights)if(!std::isfinite(weight)||weight< -8.f||weight>8.f)return false;
  auto n=out;n[0]=field(n[0],c.x,0,14);n[2]=field(n[2],c.y,0,14);
  n[0]=field(n[0],c.columns-1,16,6);n[2]=field(n[2],c.rows-1,16,6);
  n[1]=field(n[1],c.region68-1,0,9);n[3]=field(n[3],c.region64-1,0,9);
  constexpr std::array<unsigned,5>indices{2,0,3,1,3};for(unsigned i=0;i<5;++i)n[5+i]=field(n[5+i],c.thresholds[indices[i]],14,18);
  // Native input+16 is an offset operand; its caller copies ISPInputData word1948.
  // A left-shift instruction is not evidence that this operand is a shift count.
  uint32_t shifted=(uint32_t(0)-c.offset16)<<13;for(unsigned i=10;i<15;++i)n[i]=(n[i]&0x1fff)|shifted;
  for(unsigned i=0;i<3;++i){auto rounded=uint32_t(int32_t(std::round(c.weights[i]*16.f)));n[15]=field(n[15],rounded,9+8*i,7);}
  n[16]=field(n[16],c.offset16,14,18);n[17]=(n[17]&0xffff)|(c.selector<<16);n[17]=field(n[17],c.bit76,9,1);n[17]=field(n[17],c.enable,0,1);
  out=n;return true;
 }
};
}

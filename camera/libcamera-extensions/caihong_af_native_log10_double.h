/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <bit>
#include <cstdint>
namespace libcamera::caihong {
/* StockAndroid libm log10(1BD48), exact ELFconstants andinstructionorder.
 * Round-to-nearest/gradualunderflow/no contraction. Valueonly; errno and
 * floating exception flags are not reproduced. */
struct NativeLog10Double {
 static double d(uint64_t bits){return std::bit_cast<double>(bits);}
 static double value(double input){
  uint64_t bits=std::bit_cast<uint64_t>(input),magnitude=bits&0x7fffffffffffffffull;
  if(!magnitude)return d(0xfff0000000000000ull);
  if(magnitude>0x7ff0000000000000ull)return d(bits|0x0008000000000000ull);
  if(bits&0x8000000000000000ull)return d(0x7ff8000000000000ull);
  if(bits==0x7ff0000000000000ull)return input;
  if(bits==0x3ff0000000000000ull)return 0.0;
  int32_t exponent=-1023;
  if(bits<0x0010000000000000ull){input=input*d(0x4350000000000000ull);bits=std::bit_cast<uint64_t>(input);exponent=-1077;}
  uint32_t high=uint32_t(bits>>32),mantissa=high&0xfffff,reduction=mantissa+0x95f64;
  uint64_t normalized=uint64_t(((reduction&0x100000)|mantissa)^0x3ff00000)<<32|uint32_t(bits);
  double x=d(normalized)-1.0,s=x/(x+2.0),z=s*s,w=z*z;
  double odd=w*C_3a20+C_33d8;
  double even=C_3920*w+C_5050;
  odd=odd*w+C_5058;even=even*w+C_49e0;odd=odd*w+C_49e8;
  double halfSquare=x*(x*0.5),polynomial=w*even+z*odd;
  double split=d(std::bit_cast<uint64_t>(x-halfSquare)&0xffffffff00000000ull);
  double low=((x-split)-halfSquare)+s*(halfSquare+polynomial);
  double k=double(exponent+int32_t(high>>20)+int32_t(reduction>>20));
  double logHigh=k*C_3a68,scaledHigh=split*C_3778;
  double combined=logHigh+scaledHigh;
  double correction=k*C_3658+(low+split)*C_3928;
  double roundoff=scaledHigh+(logHigh-combined);
  double tail=low*C_3778+correction;
  return combined+(roundoff+tail);
 }
private:
 static constexpr double C_3a20=std::bit_cast<double>(uint64_t(0x3fc2f112df3e5244ull));
 static constexpr double C_33d8=std::bit_cast<double>(uint64_t(0x3fc7466496cb03deull));
 static constexpr double C_3920=std::bit_cast<double>(uint64_t(0x3fc39a09d078c69full));
 static constexpr double C_5050=std::bit_cast<double>(uint64_t(0x3fcc71c51d8e78afull));
 static constexpr double C_5058=std::bit_cast<double>(uint64_t(0x3fd2492494229359ull));
 static constexpr double C_49e0=std::bit_cast<double>(uint64_t(0x3fd999999997fa04ull));
 static constexpr double C_49e8=std::bit_cast<double>(uint64_t(0x3fe5555555555593ull));
 static constexpr double C_3a68=std::bit_cast<double>(uint64_t(0x3fd34413509f6000ull));
 static constexpr double C_3928=std::bit_cast<double>(uint64_t(0x3dbb9438ca9aadd5ull));
 static constexpr double C_3778=std::bit_cast<double>(uint64_t(0x3fdbcb7b15200000ull));
 static constexpr double C_3658=std::bit_cast<double>(uint64_t(0x3d59fef311f12b36ull));
};
}

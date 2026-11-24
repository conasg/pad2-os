/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <bit>
#include <cstdint>

namespace libcamera::caihong {
/* Stock runtime libm.so log10f1BF14..1C088, value computation only.
 * Round-to-nearest, gradual underflow, no contraction/reassociation. Does not
 * reproduce errno or floating exception flags. Constants are exact ELF bits.
 */
struct NativeLog10 {
 static float f(uint32_t bits) { return std::bit_cast<float>(bits); }
 static float value(float input)
 {
  uint32_t bits = std::bit_cast<uint32_t>(input);
  uint32_t magnitude = bits & 0x7fffffff;
  if (!magnitude) return f(0xff800000);
  if (magnitude > 0x7f800000) return f(bits | 0x00400000);
  if (bits & 0x80000000) return f(0x7fc00000);
  if (bits == 0x7f800000) return input;
  int32_t exponent = -127;
  if (bits < 0x00800000) {
   input = input * f(0x4c000000);
   bits = std::bit_cast<uint32_t>(input);
   exponent = -152;
  }
  if (bits == 0x3f800000) return 0.f;
  const uint32_t mantissa = bits & 0x007fffff;
  const uint32_t reduction = mantissa + 0x004afb0d;
  const float x = f(((reduction & 0x00800000) | mantissa) ^ 0x3f800000) - 1.f;
  const float s = x / (x + 2.f);
  const float z = s * s;
  const float w = z * z;
  const float halfSquare = x * (x * .5f);
  const float a = w * f(0x3e91e9ee) + f(0x3f2aaaaa);
  const float b = w * f(0x3e789e26) + f(0x3eccce13);
  const float polynomial = z * a + w * b;
  const float high = f(std::bit_cast<uint32_t>(x - halfSquare) & 0xfffff000);
  const float low = ((x - high) - halfSquare) + s * (halfSquare + polynomial);
  const float k = float(exponent + int32_t(bits >> 23) + int32_t(reduction >> 23));
  const float correction = k * f(0x355427db) + (low + high) * f(0xb804ead9);
  const float tail = low * f(0x3ede6000) + correction;
  const float split = high * f(0x3ede6000) + tail;
  return k * f(0x3e9a2080) + split;
 }
};
}

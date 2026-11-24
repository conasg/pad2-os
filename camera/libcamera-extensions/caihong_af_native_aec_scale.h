/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <cstdint>
namespace libcamera::caihong {
/* Original IFEBLS121 74f388..74f434 stretch calculation. Caller must establish
 * the selected module/feature flags, maximum and black-level offset. The
 * impossible active subtraction that aborts natively is rejected unchanged.
 */
struct NativeAecScale {
 static bool calculate(uint32_t moduleEnable, uint8_t featureFlags,
                       uint32_t offset, uint32_t maximum, float &out)
 {
  float next = 1.f;
  if (moduleEnable == 1 && (featureFlags & 0x20) && offset && maximum != offset) {
   if (maximum < offset) return false;
   next = float(maximum) / float(maximum - offset);
  }
  out = next;
  return true;
 }
};
}

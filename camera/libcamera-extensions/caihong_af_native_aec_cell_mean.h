/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <cmath>
#include <cstdint>
#include <span>

namespace libcamera::caihong {
/* CalFrameLuma 59710..59814. The producer supplies clipped cell luminance,
 * explicit crop masks and its selected-cell denominator. Unused cells in the
 * original fixed 3072-cell array must have masks other than one. This interface
 * accepts only finite nonnegative luminance and never chooses a crop policy.
 */
struct NativeAecCellMean {
 static bool calculate(std::span<const float> cells,
                       std::span<const uint32_t> mask,
                       uint32_t denominator, float &out)
 {
  if (cells.empty() || cells.size() > 3072 || mask.size() != cells.size() ||
      !denominator)
   return false;
  for (float value : cells)
   if (!std::isfinite(value) || value < 0)
    return false;
  float sum = 0;
  for (size_t i = 0; i < cells.size(); ++i)
   if (mask[i] == 1)
    sum = sum + cells[i];
  out = std::fmin(std::fmax(sum / float(denominator), 0.1f), 255.f);
  return true;
 }
};
}

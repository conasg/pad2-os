/* Recovered from pinned OnePlus libAF.so ParseHWStatCentral (+0x5108c).
 * Offline parity component. Not connected to Linux capture: native BF statistics
 * acquisition and active Android parser selection must be established first.
 */
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>

namespace libcamera {
struct CaihongAfNativeCentralStats {
 struct Channel { uint64_t luma, focus; uint32_t pixels; };
 struct Region { std::array<Channel, 3> channels; };
 struct Result { float combined, normalized, selected; };

 static std::optional<Result> calculate(std::span<const Region> regions,
                         std::span<const uint32_t> indices,
                         uint32_t roiCount, int32_t configuredCount,
                         uint32_t blendMode, float weight, uint32_t selector)
 {
  // Reject malformed Linux inputs; no claim of Android's invalid-input policy.
  if (configuredCount <= 0 || !std::isfinite(weight)) return std::nullopt;
  const uint32_t used = roiCount <= 36 ? std::min(roiCount, static_cast<uint32_t>(configuredCount)) : 0;
  if (indices.size() < used) return std::nullopt;
  for (uint32_t i = 0; i < used; ++i)
   if (indices[i] >= regions.size()) return std::nullopt;
  std::array<float, 3> luma{}, focus{}, norm{};
  std::array<uint32_t, 3> pixels{};
  if (roiCount <= 36) {
   for (uint32_t i = 0; i < roiCount && i < static_cast<uint32_t>(std::max(configuredCount, 0)); ++i) {
    const auto &region = regions[indices[i]];
    for (unsigned c = 0; c < 3; ++c) {
     const auto &channel = region.channels[c];
     if (channel.pixels >= 33) {
      pixels[c] += channel.pixels;
      luma[c] += static_cast<float>(channel.luma);
      focus[c] += static_cast<float>(channel.focus);
     }
    }
   }
  }
  // Android only normalizes H1 and V here. H2 is normalized on selection.
  for (unsigned c : {0u, 2u})
   norm[c] = (focus[c] * static_cast<float>(pixels[c])) /
             (std::fmax(luma[c], 1.0f) * static_cast<float>(configuredCount));
  auto blend = [blendMode, weight](float h, float v) {
   if (blendMode == 1) return std::fma(h - v, weight, v);
   if (blendMode == 2) return std::fma(v - h, weight, h);
   return (h + v) * 0.5f;
  };
  Result result{blend(focus[0], focus[2]), blend(norm[0], norm[2]), 0};
  switch (selector) {
  case 0: result.selected = focus[0]; break;
  case 1: result.selected = norm[0]; break;
  case 2: result.selected = focus[1]; break;
  case 3: result.selected = (focus[1] * static_cast<float>(pixels[1])) /
                           (std::fmax(luma[1], 1.0f) * static_cast<float>(configuredCount)); break;
  case 4: result.selected = focus[2]; break;
  case 5: result.selected = norm[2]; break;
  case 6: result.selected = result.combined; break;
  default: result.selected = result.normalized; break;
  }
  return result;
 }
};
} // namespace libcamera

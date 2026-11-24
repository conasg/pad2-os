/* OnePlus libAF.so +0x51874 ParseHWStatBase accumulation/selection kernel.
 * Preserves its two-lane float32 reduction and explicit fused final blend.
 * Caller supplies validated region weights; face/rank/luma weight generation
 * and parser dispatch are separate contracts, not approximated here.
 * Not connected to the live Linux camera pipeline.
 */
#pragma once
#include "caihong_af_native_central_stats.h"
#include <limits>

namespace libcamera {
struct CaihongAfNativeWeightedStats {
 using Region = CaihongAfNativeCentralStats::Region;
 struct Result { float combined, normalized, selected; uint64_t minimumLuma; };

 static std::optional<Result> calculate(std::span<const Region> regions,
                         std::span<const float> regionWeights,
                         uint32_t blendMode, float blendWeight, uint32_t selector)
 {
  if (regions.size() > 36 || regionWeights.size() != regions.size() ||
      !std::isfinite(blendWeight)) return std::nullopt;
  for (float w : regionWeights)
   if (!std::isfinite(w) || w < 0) return std::nullopt;
  struct Sums { float focus{}, luma{}, weight{}; uint32_t pixels{}; };
  std::array<float, 3> raw{}, normalized{};
  uint64_t minimum = std::numeric_limits<uint64_t>::max();
  for (unsigned c = 0; c < 3; ++c) {
   std::array<Sums, 2> lanes{};
   auto add = [&](Sums &s, size_t index) {
    const auto &v = regions[index].channels[c];
    if (v.pixels < 33) return;
    const float weight = regionWeights[index];
    s.focus += weight * static_cast<float>(v.focus);
    s.luma += static_cast<float>(v.luma);
    s.weight += weight;
    s.pixels += v.pixels;
   };
   size_t paired = regions.size() & ~size_t{1};
   for (size_t i = 0; i < paired; i += 2) {
    add(lanes[0], i);
    add(lanes[1], i + 1);
   }
   // The binary adds odd lane first, then even, then the unpaired tail.
   Sums s{lanes[1].focus + lanes[0].focus,
          lanes[1].luma + lanes[0].luma,
          lanes[1].weight + lanes[0].weight,
          lanes[1].pixels + lanes[0].pixels};
   if (paired != regions.size()) add(s, paired);
   raw[c] = (s.focus * static_cast<float>(regions.size())) / std::fmax(s.weight, 1.0f);
   normalized[c] = (raw[c] * static_cast<float>(s.pixels)) / std::fmax(s.luma, 1.0f);
   if (s.pixels) {
    float mean = s.luma / static_cast<float>(s.pixels);
    // AArch64 FCVTZS saturates; avoid undefined C++ conversion above INT64_MAX.
    uint64_t integer = mean >= 0x1p63f ? uint64_t(std::numeric_limits<int64_t>::max()) :
                                       static_cast<uint64_t>(static_cast<int64_t>(mean));
    minimum = std::min(minimum, integer);
   }
  }
  auto blend = [blendMode, blendWeight](float h, float v) {
   if (blendMode == 1) return std::fma(h - v, blendWeight, v);
   if (blendMode == 2) return std::fma(v - h, blendWeight, h);
   return (h + v) * .5f;
  };
  Result out{blend(raw[0], raw[2]), blend(normalized[0], normalized[2]), 0,
             minimum == std::numeric_limits<uint64_t>::max() ? 0 : minimum};
  switch (selector) {
  case 0: out.selected = raw[0]; break;
  case 1: out.selected = normalized[0]; break;
  case 2: out.selected = raw[1]; break;
  case 3: out.selected = normalized[1]; break;
  case 4: out.selected = raw[2]; break;
  case 5: out.selected = normalized[2]; break;
  case 6: out.selected = out.combined; break;
  default: out.selected = out.normalized; break;
  }
  return out;
 }
};
} // namespace libcamera

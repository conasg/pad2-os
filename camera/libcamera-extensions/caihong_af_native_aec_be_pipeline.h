/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_aec_be_dma.h"
#include "caihong_af_native_aec_parsed_cell.h"

namespace libcamera::caihong {
/* Owned scratch for one camera/processing thread. No frame-loop allocation.
 * Caller supplies the selected source geometry, coefficient configuration and
 * DMA sum scale explicitly. This does not select their platform semantics or
 * validate frame ownership, timestamps, lens settling or mode transitions.
 */
class NativeAecBePipeline {
public:
 bool produce(std::span<const uint8_t> raw, float sumScale,
              const NativeAecAfGrid::Configuration &configuration,
              std::array<float, 256> &grid, std::span<float> samples = {})
 {
  if (!NativeAecAfGridReduce::dimensions(configuration.width, configuration.height))
   return false;
  const uint64_t count = uint64_t(configuration.width) * configuration.height;
  if (count > cells_.size() || raw.size() != count * 80)
   return false;
  // BE80 always supplies both normal and saturated records. Thresholds and
  // quarter-area are unused by that explicit-record adapter branch.
  constexpr std::array<uint32_t, 4> unusedThresholds{};
  for (size_t i = 0; i < count; ++i) {
   std::array<uint8_t, 112> parsed{};
   if (!NativeAecBeDma::decode(raw.subspan(i * 80, 80), sumScale, parsed) ||
       !NativeAecParsedCell::convert(parsed, true, 0, unusedThresholds, cells_[i]))
    return false;
  }
  return NativeAecAfGrid::produce(std::span(cells_).first(count), configuration, grid, samples);
 }

private:
 std::array<NativeAecAfGrid::Cell, 3072> cells_{};
};
}

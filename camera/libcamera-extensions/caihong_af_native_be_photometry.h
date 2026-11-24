/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_aec_be_pipeline.h"
#include "caihong_af_native_aec_cell_mean.h"
#include "caihong_af_native_frame_photometry.h"

namespace libcamera::caihong {
/* One camera/thread owns the scratch. Full-frame metering only: crop policy,
 * frame/exposure association and the selected coefficients remain the caller's
 * responsibility. No allocation in the frame loop and no Android executable.
 */
class NativeBePhotometry {
public:
 struct Result {
  std::array<float, 256> grid;
  float mean;
  NativeFramePhotometry::Result photometry;
 };
 bool fullFrame(std::span<const uint8_t> raw, float sumScale,
                const NativeAecAfGrid::Configuration &configuration,
                const NativeFramePhotometry::Exposure &exposure,
                const NativeFramePhotometry::Calibration &calibration,
                Result &out)
 {
  const uint64_t count = uint64_t(configuration.width) * configuration.height;
  if (!count || count > samples_.size())
   return false;
  Result next{};
  if (!pipeline_.produce(raw, sumScale, configuration, next.grid,
                         std::span(samples_).first(count)) ||
      !NativeAecCellMean::calculate(std::span(samples_).first(count),
                         std::span(mask_).first(count), uint32_t(count), next.mean) ||
      !NativeFramePhotometry::calculate(next.mean, exposure, calibration,
                                        next.photometry))
   return false;
  out = next;
  return true;
 }
 NativeBePhotometry() { mask_.fill(1); }
private:
 NativeAecBePipeline pipeline_;
 std::array<float, 3072> samples_{};
 std::array<uint32_t, 3072> mask_{};
};
}

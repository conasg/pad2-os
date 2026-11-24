/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_photometry.h"

namespace libcamera::caihong {
/* Typed composition of the qualified original non-HDR, non-override path.
 * The caller must associate the exposure with the statistics source frame.
 * This is the light-level producer, not weighted metering or AE convergence.
 * Calibration is explicit per-unit input; no fitted or generic defaults.
 */
struct NativeFramePhotometry {
 struct Exposure { uint64_t timeNs; float linearGain; };
 struct Calibration {
  float referenceSensitivity, indexOrigin;
  uint32_t enabled;
  float offset, blend;
 };
 struct Result { float sensitivity, index, rawLevel, level; };
 static bool calculate(float cellMean, const Exposure &exposure,
                       const Calibration &calibration, Result &out)
 {
  if (!std::isfinite(cellMean) || cellMean < 0.1f || cellMean > 255.f ||
      !exposure.timeNs || !std::isfinite(exposure.linearGain) ||
      exposure.linearGain <= 0 ||
      !std::isfinite(calibration.referenceSensitivity) ||
      calibration.referenceSensitivity <= 0 ||
      !std::isfinite(calibration.indexOrigin) ||
      !std::isfinite(calibration.offset) || !std::isfinite(calibration.blend))
   return false;
  Result next{};
  next.sensitivity = exposure.linearGain * float(exposure.timeNs);
  if (!std::isfinite(next.sensitivity) || next.sensitivity <= 0)
   return false;
  next.index = NativeAecPhotometry::exposureIndex(next.sensitivity,
                       calibration.referenceSensitivity, calibration.indexOrigin);
  // Original virtual reset58A94 precedes every595A4 calculation.
  NativeAecPhotometry::State state{-1.f, -1.f, -1.f};
  NativeAecPhotometry::Input input{cellMean, next.index,
       calibration.referenceSensitivity, calibration.enabled,
       calibration.offset, calibration.blend, 0, 0.f};
  NativeAecPhotometry::update(state, input);
  next.rawLevel = state.previous;
  next.level = NativeAecPhotometry::clamp(next.rawLevel);
  out = next;
  return true;
 }
};
}

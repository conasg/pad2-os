/* Original libAF.so +0x9b520 HCSceneDetect. Offline, no new scene policy. */
#pragma once
#include <array>
#include <cmath>
#include <cstdint>

namespace libcamera::caihong {
struct NativeFocusScene {
 struct Input {
  uint32_t flag8, firstRun, stepOverride;
  float focusValue, brightness, auxiliary392;
  uint32_t eventFlags, hsfCount;
  int32_t compensationIndex;
  bool hasHsf;
 };
 struct Configuration {
  float lowContrastThreshold, darkStepThreshold;
  bool llsEnabled;
  float llsFocusThreshold, llsAuxThreshold, llsBrightnessThreshold;
  bool ellEnabled;
  float ellFocusThreshold, ellAuxThreshold;
  std::array<float, 3> lightLevels;
  bool hsfEnabled;
  uint32_t hsfMinimumCount;
  int32_t hsfMaximumIndex;
 };
 struct State {
  uint32_t lightLevel{}, eventFlag{}, lowContrast{}, stepSelector{};
  uint32_t lls{}, ell{}, latchedLls{}, dark{}, hsf{}, historyMask{};
 };
 static void update(State &s, const Input &i, const Configuration &c)
 {
  float truncated = std::trunc(i.focusValue);
  s.eventFlag = i.eventFlags & 2u;
  s.lowContrast = c.lowContrastThreshold > truncated;
  s.stepSelector = i.stepOverride ? i.stepOverride : uint32_t(!(i.brightness > c.darkStepThreshold));
  s.lls = c.llsEnabled && i.brightness > c.llsBrightnessThreshold &&
          c.llsFocusThreshold > truncated && i.auxiliary392 > c.llsAuxThreshold;
  if (s.lls) s.latchedLls = 1;
  s.ell = c.ellEnabled && i.flag8 && !(i.focusValue >= c.ellFocusThreshold) &&
          i.auxiliary392 > c.ellAuxThreshold;
  // Keep the original ordered comparisons, including its NaN branch behaviour.
  bool bright = i.brightness > c.lightLevels[0];
  if (bright) s.lightLevel = s.dark = 0;
  else {
   s.lightLevel = !(i.brightness > c.lightLevels[2]) ? 3u :
                  i.brightness > c.lightLevels[1] ? 1u : 2u;
   s.dark = 1;
  }
  if (i.hasHsf && c.hsfEnabled)
   s.hsf = i.hsfCount >= c.hsfMinimumCount && i.compensationIndex <= c.hsfMaximumIndex;
  s.historyMask |= i.firstRun | (i.flag8 << 1) | (i.stepOverride << 2);
 }
};
} // namespace libcamera::caihong

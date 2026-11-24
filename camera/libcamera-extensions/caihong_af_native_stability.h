/* libAF.so +0x9bb10 HCUpdateStableStatus, translated without trigger policy.
 * Still an offline component; it does not establish physical lens settling.
 */
#pragma once
#include <cstdint>

namespace libcamera::caihong {
struct NativeFocusStability {
 struct State {
  bool stable;                 // HC+1900
  uint32_t convergedCount;      // HC+1904
  uint32_t unstableCount;       // HC+1908
 };
 struct Configuration {
  bool resetOnFirstRunFlag;    // tuning+628; flag's upstream meaning not recovered
  uint32_t threshold;          // tuning+632
 };

 static void update(State &s, float aeConvergence, bool firstRun,
                    bool firstRunFlag, const Configuration &config)
 {
  uint32_t count = aeConvergence >= 100.f ? s.convergedCount + 1u : 0u;
  s.convergedCount = count;
  if (firstRun && firstRunFlag && config.resetOnFirstRunFlag) {
   s.convergedCount = 0;
   s.stable = config.threshold == 0;
  } else if (count > 100) {
   s.convergedCount = 100;
   if (config.threshold <= 100) s.stable = true;
  } else if (count >= config.threshold) {
   s.stable = true;
  } else if (!count) {
   s.stable = false;
  }
  // A positive count below threshold retains the previous stable flag.
  s.unstableCount = s.stable ? 0u : s.unstableCount + 1u;
 }
};
} // namespace libcamera::caihong

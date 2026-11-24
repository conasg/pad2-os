/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cstdint>
namespace libcamera::caihong {
/* Original OplusAFIOUtil213B520 /2137020. Scanner/third-party overrides are
 * explicit platform inputs; neither is enabled by this bridge. The stored mode
 * precedes those overrides, and isVideo is retained except in HAL modes3/4.
 */
struct NativeAfPlatformFocusMode {
 struct State { int32_t mode; uint32_t isVideo, scene; int32_t storedMode; };
 static void read(uint32_t hal, uint32_t scene, uint32_t scanner,
                  uint32_t thirdParty, State &state)
 {
  int32_t mode;
  switch (hal) {
  case 0: mode = 5; break;
  case 1: mode = 0; break;
  case 2: mode = 4; break;
  case 3: mode = 2; state.isVideo = 1; break;
  case 4: mode = 1; state.isVideo = 0; break;
  case 5: mode = 3; break;
  default: mode = -1; break;
  }
  constexpr std::array<int32_t, 12> table{0,0,3,0,0,0,0,0,3,0,0,0};
  const uint32_t index = scene - 2;
  if (index <= 11 && ((0x925u >> index) & 1))
   mode = table[index];
  state.scene = scene;
  state.storedMode = mode;
  if (mode == 0 && scanner == 1)
   mode = 2;
  if (mode == 0 && thirdParty == 1)
   mode = 1;
  state.mode = mode;
 }
 static uint32_t toHal(int32_t mode, uint32_t isVideo)
 {
  switch (mode) {
  case 0: return 1;
  case 1: case 2: return isVideo == 1 ? 3 : 4;
  case 3: return 5;
  case 4: return 2;
  case 5: return 0;
  default: return 6;
  }
 }
 // libcamera control_ids_core.yaml: Manual0, Auto1, Continuous2.
 // Stream use selects continuous-video2 or continuous-picture1 in Android.
 static bool standard(uint32_t mode, bool video, int32_t &out)
 {
  if (mode > 2)
   return false;
  out = mode == 0 ? 5 : mode == 1 ? 0 : video ? 2 : 1;
  return true;
 }
};
}

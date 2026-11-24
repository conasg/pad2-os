/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
namespace libcamera::caihong {
/* Original BD4E8 ->40F8C: the published packet begins rectangle[4],type;
 * the watcher input begins type,rectangle[4]. Preserve opaque word bits and
 * output padding; no rectangle scaling or ROI selection policy is introduced. */
struct NativeRoiMonitorInput {
 static bool convert(std::span<const uint8_t>published,std::array<uint8_t,20>&out){
  if(published.size()<20)return false;std::array<uint8_t,20>next{};
  for(size_t i=0;i<4;++i)next[i]=published[16+i];
  for(size_t i=0;i<16;++i)next[4+i]=published[i];
  out=next;return true;
 }
};
}

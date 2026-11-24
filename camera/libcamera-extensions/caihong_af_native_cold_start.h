/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_context_initialize.h"
namespace libcamera::caihong {
/* Original416A8 with warm-start cache disabled or absent. Default position is
 * the explicit selected gyro-tuning+80word. No file access/cache parser here.
 * Position validation/calibrated mapping/lens writes belong to the caller.
 */
struct NativeAfColdStart {
 static bool initialize(std::span<uint8_t>context,uint32_t position){
  if(context.size()!=NativeAfContextInitialize::Size)return false;
  using I=NativeAfContextInitialize;I::put(context,200,uint32_t(0));I::put(context,132,position);I::put(context,1380,uint32_t(0));I::put(context,14194,uint16_t(position));I::put(context,13416,position);return true;
 }
};
}

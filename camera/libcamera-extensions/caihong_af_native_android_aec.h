/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_aec_input.h"
namespace libcamera::caihong {
/* Pinned Android Oplus adapter217d640 SetParam external type4 -> native12.
 * Exactly one AEC entry per call domain; initial 96-byte stack payload is zero.
 * Source luma pointer/count pass through unchanged. Their producer is separate.
 */
struct NativeAndroidAec {
 static bool convert(std::span<const uint8_t>source,NativeAecInput::Payload&out){
  if(source.size()<308)return false;NativeAecInput::Payload next{};
  auto copy=[&](size_t dst,size_t src,size_t n){for(size_t i=0;i<n;++i)next.bytes[dst+i]=source[src+i];};
  copy(0,0,16);copy(16,16,1);copy(20,20,4);copy(24,32,4);copy(32,24,8);
  copy(40,36,12);copy(56,48,20);copy(84,68,4);copy(88,300,8);
  out=next;return true;
 }
};
}

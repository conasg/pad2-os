/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
namespace libcamera::caihong {
/* Android217d640 external type7 -> native13/656bytes. Single-entry call domain
 * with independent nonoverlapping input and zeroed stack output. Counts above32
 * retain their original U16 value, while array copying is capped at32. */
struct NativeAndroidMotion {
 static bool convert(std::span<const uint8_t>source,std::array<uint8_t,656>&out){
  if(source.size()<656)return false;std::array<uint8_t,656>next{};
  auto copy=[&](size_t off,size_t n){std::copy_n(source.begin()+off,n,next.begin()+off);};
  copy(0,4);copy(4,2);copy(392,4);
  unsigned count=unsigned(source[4])|unsigned(source[5])<<8;count=std::min(count,32u);
  for(size_t off:{8u,136u,264u})copy(off,count*4);copy(400,count*8);
  out=next;return true;
 }
};
}

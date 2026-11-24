/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <span>
#include <algorithm>
#include <cstdint>
#include <cstring>
namespace libcamera::caihong {
/* OriginalBF8B8/BFAD8filter construction/reset andBD3DC/BD46CROI
 * construction/reset. ROI padding41..43survives. No tuning/context binding or
 * actual watcher inputs are selected by these primitives.
 */
struct NativeAfMonitorPrimitives {
 template<class T>static void put(std::span<uint8_t>b,size_t at,T v){std::memcpy(b.data()+at,&v,sizeof(v));}
 static bool filter(std::span<uint8_t>b,bool reset){
  if(b.size()!=96)return false;
  std::fill(b.begin(),b.end(),0);if(reset){put(b,4,uint64_t(1));put(b,84,uint32_t(2));}return true;
 }
 static bool roi(std::span<uint8_t>b){
  if(b.size()!=76)return false;
  std::fill_n(b.begin(),36,0);put(b,36,UINT32_MAX);b[40]=0;std::fill_n(b.begin()+44,32,0);return true;
 }
};
}

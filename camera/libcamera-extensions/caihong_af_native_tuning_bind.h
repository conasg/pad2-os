/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_context_initialize.h"
namespace libcamera::caihong {
/* Original2A7A8..2A934 aliases eighteen selected modules and fourteen metadata
 * bytes; 7BE14 deinterleaves twelve position pairs; 88144 binds ROI tuning.
 * Tokens are opaque. Their selected data/lifetime and pointer-graph ownership
 * must be validated by the caller; no original runtime-settings overrides or
 * whole manager initialization is implied by these operations.
 */
struct NativeAfTuningBind {
 using B=std::span<uint8_t>;using R=std::span<const uint8_t>;
 static bool overlap(R a,R b){auto x=reinterpret_cast<uintptr_t>(a.data()),y=reinterpret_cast<uintptr_t>(b.data());return x<=y?y-x<a.size():x-y<b.size();}
 static bool selected(B context,R descriptor){
  if(context.size()!=NativeAfContextInitialize::Size||descriptor.size()!=424||overlap(context,descriptor))return false;
  std::memcpy(context.data()+1288360,descriptor.data(),144);
  std::memcpy(context.data()+1288768,descriptor.data()+408,14);return true;
 }
 static bool positionKnots(B destination,R pairs){
  if(destination.size()!=96||pairs.size()!=96||overlap(destination,pairs))return false;
  for(size_t i=0;i<12;++i){std::memcpy(destination.data()+i*4,pairs.data()+i*8,4);std::memcpy(destination.data()+48+i*4,pairs.data()+4+i*8,4);}return true;
 }
 static bool roi(B destination,uint64_t roiTuning,uint64_t commonTuning){
  if(destination.size()!=1752||!roiTuning||!commonTuning)return false;
  NativeAfContextInitialize::put(destination,1736,roiTuning);NativeAfContextInitialize::put(destination,1744,commonTuning);return true;
 }
};
}

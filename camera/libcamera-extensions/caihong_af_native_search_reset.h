/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_resets.h"
namespace libcamera::caihong {
/* Original47F90 search reset and deque trim. The backend owns storage reads and
 * releases; these are memory operations, not native algorithm callbacks. */
struct NativeSearchReset {
 template<class Storage>static bool apply(NativeFocusResets::Bytes state,NativeFocusResets::Bytes frame,Storage&storage){
  using R=NativeFocusResets;
  if(state.size()<424||frame.size()<212)return false;
  uint64_t front=R::read<uint64_t>(state,384),end=R::read<uint64_t>(state,392);
  if(end<front||(end-front)%8||end-front>8*4096)return false;
  R::write(state,144,uint32_t(0));R::zero(state,0,136);R::write(state,196,uint32_t(0));R::write(state,232,uint64_t(0));R::write(state,12,uint32_t(1));R::write(frame,208,uint32_t(0));frame[92]=0;R::write(state,416,uint64_t(0));
  while(end-front>=17){auto block=storage.read(front);if(!block)return false;if(!storage.release(*block))return false;front+=8;R::write(state,384,front);end=R::read<uint64_t>(state,392);}
  uint64_t maps=(end-front)>>3;if(maps==1)R::write(state,408,uint64_t(512));else if(maps==2)R::write(state,408,uint64_t(1024));
  return true;
 }
};
} // namespace libcamera::caihong

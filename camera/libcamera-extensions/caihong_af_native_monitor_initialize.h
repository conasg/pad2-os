/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_monitor_publish.h"
#include <cstring>
namespace libcamera::caihong {
/* Original C08F8 constructor, C0970 reset, CD758 motion initialization.
 * Only original written bytes change. Caller owns reserved/ambient bytes;
 * zero-initializing a fresh allocation is a separate explicit ownership policy.
 * No pointer binding, platform input selection or whole-manager startup here.
 */
struct NativeMonitorInitialize {
 using P=NativeMonitorPublish;
 enum class SceneAction {Construct,Reset};
 static bool scene(P::Bytes s,SceneAction action){
  if(s.size()!=P::SceneSize||(action!=SceneAction::Construct&&action!=SceneAction::Reset))return false;
  if(action==SceneAction::Construct){std::fill_n(s.begin(),12,0);std::fill_n(s.begin()+2276,8,0);}
  std::fill_n(s.begin()+128,2048,0);P::set(s,2272,0);P::set(s,2284,786436);P::set(s,2288,0);return true;
 }
 static bool motion(P::Bytes s){
  if(s.size()!=P::MotionSize)return false;
  std::fill(s.begin(),s.end(),0);return true;
 }
};
}

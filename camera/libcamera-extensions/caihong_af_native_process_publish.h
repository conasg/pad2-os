/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_context_initialize.h"
#include "caihong_af_native_monitor_publish.h"
#include "caihong_af_native_tuning_bind.h"
namespace libcamera::caihong {
/* Complete SetProcessData40E1C, including its real six publishers. This
 * publishes the preceding RunProcessData results; it does not run or replace
 * their depth/scene/motion/gravity/ROI measurements or choose source units.
 */
struct NativeAfProcessPublish {
 using P=NativeMonitorPublish;
 static bool publish(P::Bytes manager,P::Bytes context,P::Read sceneConfig){
  if(manager.size()!=22608||context.size()!=NativeAfContextInitialize::Size||
     sceneConfig.size()!=76||NativeAfTuningBind::overlap(manager,context)||
     NativeAfTuningBind::overlap(manager,sceneConfig)||
     NativeAfTuningBind::overlap(context,sceneConfig))return false;
  auto copy=[&](size_t dst,P::Read source,size_t at,size_t count){
   std::copy_n(source.begin()+at,count,context.begin()+dst);
  };
  copy(1288784,manager,216,848);
  copy(1290480,manager,4304,6);
  P::aec(manager.subspan(4336,P::SceneSize),context,sceneConfig);
  P::motion(manager.subspan(6632,P::MotionSize),context);
  copy(1290736,manager,7372,20);
  P::roi(manager.subspan(7392,P::RoiSize),context);
  copy(1293488,context,12672,8);
  copy(1293496,context,12680,1);
  copy(1293376,context,12560,48);
  copy(1293424,context,12608,64);
  return true;
 }
};
}

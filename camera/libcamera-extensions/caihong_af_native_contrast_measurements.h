/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_process_publish.h"
#include "caihong_af_native_scene_measurement.h"
#include "caihong_af_native_motion_measurement.h"
#include "caihong_af_native_gravity_measurement.h"
#include "caihong_af_native_pd_confidence_curve.h"
#include "caihong_af_native_log10.h"
namespace libcamera::caihong {
/* Measurement producer for a fresh session that never supplies PD/ToF samples
 * or external ROI detections. This does not support dropping an active depth
 * history, changing capabilities in place, or substituting for a PD producer.
 * Caller owns source-frame association and selected tuning. The published
 * measurement view is the contract; unused depth history/debug text is absent.
 * Selected PD algorithm capability must be one, as in the qualified tuning.
 */
class NativeContrastMeasurements {
public:
 using P=NativeMonitorPublish;using S=NativeSceneMeasurement;
 bool run(P::Bytes manager,P::Bytes context,P::Read sceneConfig,
          std::span<const float> luma,
          std::span<const NativePdConfidenceCurve::Point> high,
          std::span<const NativePdConfidenceCurve::Point> low){
  if(manager.size()!=22608||context.size()!=NativeAfContextInitialize::Size||
     sceneConfig.size()!=44||luma.size()!=256||context[48]||
     P::word(context,2644)||P::word(context,2680)||P::word(context,3656)||
     P::word(context,8880)||NativeAfTuningBind::overlap(manager,context))return false;
  if(high.empty()||high.size()>512||low.empty()||low.size()>512)return false;
  for(P::Read input:{sceneConfig,
     P::Read(reinterpret_cast<const uint8_t*>(luma.data()),luma.size_bytes()),
     P::Read(reinterpret_cast<const uint8_t*>(high.data()),high.size_bytes()),
     P::Read(reinterpret_cast<const uint8_t*>(low.data()),low.size_bytes())})
   if(NativeAfTuningBind::overlap(manager,input)||
      NativeAfTuningBind::overlap(context,input))return false;
  const float gain=S::get(context,3540);
  if(!std::isfinite(gain)||gain<=0)return false;
  for(float value:luma)if(!std::isfinite(value)||value<0)return false;
  for(size_t at:{size_t(2840),size_t(2968),size_t(3096),size_t(3516),size_t(3520),size_t(3524)})
   if(!std::isfinite(S::get(context,at)))return false;
  int32_t confidenceHigh,confidenceLow;
  const float noise=NativeLog10::value(gain)*20.f;
  if(!NativePdConfidenceCurve::evaluate(noise,high,confidenceHigh)||
     !NativePdConfidenceCurve::evaluate(noise,low,confidenceLow))return false;
  // Empty PD window: C37D4 output and C84DC confidence publication.
  std::fill_n(manager.begin()+216,848,0);
  P::set(manager,232,255);P::set(manager,236,UINT32_MAX);
  P::set(manager,1048,uint32_t(confidenceHigh));
  P::set(manager,1052,uint32_t(confidenceLow));
  std::fill_n(manager.begin()+4304,6,0);
  auto scene=manager.subspan(4336,P::SceneSize);
  if(P::word(context,32)==1)P::reset(scene);
  P::prepare(scene,context,sceneConfig);
  scratch_.fill(0);S::process(scene,luma,scratch_);
  auto motion=manager.subspan(6632,P::MotionSize);
  NativeMotionMeasurement::prepare(motion,context);
  NativeMotionMeasurement::process(motion);
  std::copy_n(context.begin()+3508,20,manager.begin()+7352);
  NativeGravityMeasurement::process(manager.subspan(7352,40));
  // Fresh central/default ROI with no external detections, as initialized by
  // the original ROI constructor and empty CE4F4/CE904/CF5DC/CFBCC path.
  std::fill_n(manager.begin()+15888,2616,0);
  P::set(manager,15912,1);P::set(manager,15916,1);
  return true;
 }
private:
 std::array<uint8_t,1024> scratch_{};
};
}

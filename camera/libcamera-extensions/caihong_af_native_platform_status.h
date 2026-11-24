/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_platform_state.h"
namespace libcamera::caihong {
/* OplusAFProcessor::BuildHALOutput2158650 status-only numerical phase.
 * Input is AFAlgoOutput status, whose engine producer is a separate contract.
 * HAL values are Android AF state values, not libcamera AfState values.
 */
struct NativeAfPlatformStatus {
 static bool publish(NativeAfPlatformState::State &state,uint32_t status,uint32_t &halState){
  if(state.state>8)return false;
  auto next=state;
  if(next.auxiliary2!=status){
   next.auxiliary2=status;
   uint32_t event=status==1?6:status==2?4:status==3?5:7;
   if(status>=1&&status<=3){bool handled;if(!NativeAfPlatformState::apply(next,event,handled))return false;}
  }
  constexpr std::array<uint32_t,7> states{1,2,3,4,5,6,1};
  const uint32_t index=next.state-1;
  const uint32_t value=index<states.size()?states[index]:0;
  state=next;halState=value;return true;
 }
};
}

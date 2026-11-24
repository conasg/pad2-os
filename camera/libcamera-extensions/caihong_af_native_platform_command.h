/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_platform_state.h"
namespace libcamera::caihong {
/* OplusAFProcessor215EC38..215EDC4. Trigger is the already-resolved
 * platform trigger; upstream OEM overrides are a separate contract.
 */
struct NativeAfPlatformCommand {
 static bool generate(NativeAfPlatformState::State &state,uint32_t mode,
                      uint32_t cameraMode,uint32_t trigger,uint32_t &touchState,
                      uint32_t &command){
  if(state.state>8)return false;
  auto next=state;
  if(next.mode!=mode||next.auxiliary1!=cameraMode){
   const bool skip=next.auxiliary1!=cameraMode&&(cameraMode==1||next.auxiliary1==1);
   const bool continuousPair=(mode==2&&next.mode==1)||(mode==1&&next.mode==2);
   const uint32_t event=continuousPair||mode==next.mode?3:2;
   next.mode=mode;next.auxiliary1=cameraMode;
   if(!skip){bool handled;if(!NativeAfPlatformState::apply(next,event,handled))return false;}
  }
  const uint32_t event=trigger==1?0:(trigger==2||trigger==3)?1:7;
  bool handled;if(!NativeAfPlatformState::apply(next,event,handled))return false;
  constexpr std::array<uint32_t,9> commands{1,2,2,0,3,3,2,2,2};
  const uint32_t result=commands[next.state];
  if(next.state==2||next.state==4)touchState=0;
  state=next;command=result;return true;
 }
};
}

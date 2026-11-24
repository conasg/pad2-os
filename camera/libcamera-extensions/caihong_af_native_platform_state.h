/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cstdint>
namespace libcamera::caihong {
/* Original shared CamX AFStateMachine1F6C810 numerical transition table.
 * Logging/tracing are excluded. Invalid native abort domains are rejected
 * before state mutation; unhandled events preserve state and return handled0.
 */
struct NativeAfPlatformState {
 struct State {uint32_t mode, auxiliary1, auxiliary2, state;};
 static constexpr std::array<uint32_t,5> modes{1,2,3,0,3};
 static constexpr std::array<std::array<uint32_t,64>,4> table{{
  {{3,0,0,8,0,0,0,0,8,8,0,8,8,8,8,1,3,8,0,8,8,8,8,2,3,0,0,8,4,5,3,3,3,0,0,8,4,4,4,4,3,0,0,8,5,5,5,5,8,8,0,8,8,8,8,6,8,8,0,8,8,8,8,7}},
  {{5,0,0,0,2,6,1,0,7,0,0,1,2,6,1,1,4,2,0,2,2,2,1,2,3,3,0,3,3,3,3,3,4,2,0,2,4,4,4,4,5,6,0,6,5,5,5,5,5,6,0,6,6,6,1,6,7,0,0,7,4,5,7,7}},
  {{5,0,0,0,2,6,1,0,5,0,0,1,2,6,1,1,4,2,0,2,2,2,1,2,3,3,0,3,3,3,3,3,4,2,0,2,4,4,4,4,5,6,0,6,5,5,5,5,5,6,0,6,6,6,1,6,7,0,0,7,4,5,1,7}},
  {{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0}}
 }};
 static bool apply(State &state,uint32_t event,bool &handled){
  if(event>=0x80000000u)return false;
  if(event>7||state.state==8){handled=false;return true;}
  if(state.state>7)return false;
  const uint32_t index=state.mode-1;
  const uint32_t group=index<=4?modes[index]:0;
  const uint32_t next=table[group][state.state*8+event];
  handled=next!=8;
  if(handled)state.state=next;
  return true;
 }
};
}

/* libAF.so +0x9bdd4 HCFirstRun. Backend owns exact reset/history and leaf calls. */
#pragma once
#include <algorithm>
#include <bit>
#include <cstdint>
#include <optional>

namespace libcamera::caihong {
struct NativeFocusFirstRun {
 struct Input { int32_t position; bool triggerFlag20; };
 struct Configuration {
  int32_t lowBoundary, middleBoundary, highBoundary;
  int32_t highStart, lowStart;
  bool initialOppositeMove;
  int32_t middleMultiplier, lowMultiplier, highMultiplier;
  int32_t smallWait, largeWait, stableResetCount;
 };
 struct State {
  int32_t direction, coarseStep, lower, upper, wait, nextPosition, pendingTarget;
  uint32_t moving, eventFlags;
  bool stable;
  int32_t stableWaitCount, phase, status;
 };
 template<class Backend>
 static bool start(const Input &in,const Configuration &c,State &s,Backend &b)
 {
  if(s.lower>s.upper)return false;
  b.reset(s);
  int32_t base=in.position;
  if(in.position>=c.highBoundary){s.direction=2;base=c.highStart;}
  else if(in.position<=c.lowBoundary){s.direction=1;base=c.lowStart;}
  else s.direction=in.position<=c.middleBoundary?1:2;
  s.eventFlags|=in.triggerFlag20?2u:0u;
  if(!c.initialOppositeMove){
   if(!b.steps(s,base,s.direction,1))return false;
   auto accepted=b.updateValue(s);if(!accepted)return false;
   if(!*accepted)return true; // Native early return retains prior status/phase.
   if(!b.move(s,base,s.direction,s.coarseStep))return false;
  }else{
   int32_t multiplier=in.position<=c.lowBoundary?c.lowMultiplier:
                       in.position<c.highBoundary?c.middleMultiplier:c.highMultiplier;
   int32_t opposite=s.direction==1?2:1;
   s.wait=multiplier>1?c.largeWait:c.smallWait;
   if(!b.steps(s,base,opposite,multiplier))return false;
   uint32_t distance=uint32_t(s.coarseStep)*uint32_t(multiplier);
   if(opposite!=1)distance=0u-distance;
   int32_t target=std::bit_cast<int32_t>(uint32_t(base)+distance);
   if(in.position>=c.highBoundary){if(target>s.upper)target=s.upper;}
   else if(in.position<=c.lowBoundary && target<s.lower)target=s.lower;
   s.nextPosition=std::clamp(target,s.lower,s.upper);
   s.pendingTarget=0;s.moving=0;
  }
  s.phase=s.stable?0:3;
  if(!s.stable && (s.eventFlags&2) && c.stableResetCount>=1)
   s.stableWaitCount=c.stableResetCount;
  s.status=1;return true;
 }
};
} // namespace libcamera::caihong

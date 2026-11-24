/* Original libAF.so +0x9a7d4 HCProcess control flow, without logging.
 * Callees are explicit backend operations so remaining native routines can be
 * replaced independently. A native reference backend is NOT a full CAF port.
 */
#pragma once
#include <cstdint>
#include <optional>

namespace libcamera::caihong {
struct NativeFocusDispatch {
 enum class Action : uint32_t {
  Steps, HsfInformation, Scene, Stability, FirstRun, ContinueMove,
  Coarse, Fine, HsfSearch, WaitStable, ReturnToDestination
 };
 struct Input { uint32_t firstRun; int32_t position, roiType, compensationIndex; };
 struct State {
  int32_t compensationIndex;
  uint32_t regionOne, regionTwoOrThree;
  int32_t direction, phase;
  uint32_t moving, accepted, sampleCount;
  int32_t status, nextPosition;
 };
 struct Output { int32_t status, nextPosition; };
 template<class Backend>
 static std::optional<Output> process(const Input &in, State &s,
                                     bool hasHsf, bool hsfEnabled, Backend &b)
 {
  s.compensationIndex = in.compensationIndex;
  s.regionOne = in.roiType == 1;
  s.regionTwoOrThree = (uint32_t(in.roiType) & ~1u) == 2;
  if (!in.firstRun && !b.invoke(Action::Steps, s, in.position, s.direction, 1))
   return std::nullopt;
  if (hasHsf && hsfEnabled && !b.invoke(Action::HsfInformation, s))
   return std::nullopt;
  if (!b.invoke(Action::Scene, s) || !b.invoke(Action::Stability, s))
   return std::nullopt;
  if (in.firstRun) {
   if (!b.invoke(Action::FirstRun, s)) return std::nullopt;
  } else if (s.moving) {
   if (!b.invoke(Action::ContinueMove, s)) return std::nullopt;
  } else {
   std::optional<Action> action;
   switch (s.phase) {
   case 0: action = Action::Coarse; break;
   case 1: action = Action::Fine; break;
   case 2: action = Action::HsfSearch; break;
   case 3: action = Action::WaitStable; break;
   case 4: action = Action::ReturnToDestination; break;
   default: break;
   }
   if (action && !b.invoke(*action, s, *action == Action::ReturnToDestination ? 2 : 0))
    return std::nullopt;
  }
  if (s.accepted == 1) {
   s.accepted = 0;
   ++s.sampleCount;
  }
  return Output{s.status, s.nextPosition};
 }
};
} // namespace libcamera::caihong

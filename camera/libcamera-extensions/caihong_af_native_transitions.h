/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

namespace libcamera::caihong {

/* Original HCWaitStable (+0x9fe20), ProcessMoveStatus (+0x9c5e0),
 * HCGoToDest (+0x9f78c). Actual clamp/move operations remain explicit backend
 * dependencies until the native movement implementation is connected.
 */
struct NativeFocusTransitions {
	struct WaitState {
		uint32_t convergedCount, elapsed, overrideThreshold;
		int32_t phase;
	};
	static void wait(WaitState &s, uint32_t configuredThreshold)
	{
		uint32_t threshold = s.overrideThreshold ? s.overrideThreshold : configuredThreshold;
		++s.elapsed;
		if (s.convergedCount >= threshold || s.elapsed >= 100) {
			s.phase = 0;
			s.elapsed = s.overrideThreshold = 0;
		}
	}
	static int32_t wrappedDifference(int32_t a, int32_t b)
	{
		return std::bit_cast<int32_t>(uint32_t(a) - uint32_t(b));
	}
	static int32_t nativeMagnitude(int32_t v)
	{
		return v >= 0 ? v : std::bit_cast<int32_t>(0u - uint32_t(v));
	}
	static int32_t nativeFloatToInt(float value)
	{
		if (std::isnan(value))
			return 0;
		if (value >= 2147483648.0f)
			return std::numeric_limits<int32_t>::max();
		if (value <= -2147483648.0f)
			return std::numeric_limits<int32_t>::min();
		return int32_t(value);
	}
	struct ReturnState {
		int32_t current, destination, minimum, maximum, coarseStep;
		int32_t phase, previousPhase, status, previousStatus, method, wait;
		uint32_t valueReady;
	};
	struct ReturnConfiguration {
		float distanceScale;
		int32_t smallMoveThreshold, smallWait, largeWait;
	};
	template<class Backend>
	static bool continueMove(int32_t current, int32_t target, Backend &backend)
	{
		return backend.move(current, target > current ? 1 : 2,
		                    nativeMagnitude(wrappedDifference(target, current)), 1);
	}
	template<class Backend>
	static bool returnToDestination(ReturnState &s, const ReturnConfiguration &c,
	                                int32_t requestedMethod, Backend &backend)
	{
		if (!backend.clamp(s))
			return false;
		int32_t current = s.current;
		int32_t direction = s.destination > current ? 1 : 2;
		int32_t step = nativeMagnitude(wrappedDifference(s.destination, current));
		if (s.phase != 4) {
			s.previousPhase = s.phase;
			s.phase = 4;
		}
		if (s.status != 1) {
			s.previousStatus = s.status;
			s.status = 1;
		}
		if (requestedMethod == 2)
			requestedMethod = s.method;
		else
			s.method = requestedMethod;
		if (requestedMethod == 1 && step > s.coarseStep)
			step = nativeFloatToInt(c.distanceScale * float(step));
		else if (requestedMethod == 0 && step > s.coarseStep)
			step = s.coarseStep;
		if (!backend.move(s, current, direction, step, 0))
			return false;
		if (s.valueReady == 1) {
			if (!step)
				s.status = s.previousStatus;
			return true;
		}
		int32_t remaining = nativeMagnitude(wrappedDifference(s.destination, s.current));
		if (step != remaining)
			return true;
		s.wait = step > c.smallMoveThreshold ? c.largeWait : (step ? c.smallWait : 0);
		s.phase = s.previousPhase;
		return true;
	}
};
} // namespace libcamera::caihong

/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_transitions.h"
#include <array>
#include <optional>

namespace libcamera::caihong {
/* Original +0xa747c parabolic peak interpolation and +0xa6c5c peak adjustment.
 * Logical lens positions only; no actuator access or independently chosen tuning.
 * Invalid sample indices are rejected instead of reading adjacent native memory.
 */
struct NativeFocusPeakPosition {
	struct State {
		int32_t count, direction, maximumIndex, secondIndex, thirdIndex;
		uint32_t alternate;
		float maximumValue;
		std::array<int32_t, 100> positions;
		std::array<float, 100> values;
	};
	static bool valid(int32_t i) { return i >= 0 && i < 100; }
	static std::optional<int32_t> best(const State &s)
	{
		int32_t i = s.maximumIndex;
		if (!valid(i)) return std::nullopt;
		if (i == 0 || i == s.count) return s.positions[i];
		if (!valid(i - 1) || !valid(i + 1)) return std::nullopt;
		int32_t center = s.positions[i], left = s.positions[i - 1], right = s.positions[i + 1];
		int32_t dx = NativeFocusTransitions::wrappedDifference(center, left);
		if (!dx || center == right || right == left) return center;
		float width = float(NativeFocusTransitions::wrappedDifference(right, left));
		float curvature = std::fma(s.maximumValue - s.values[i - 1], width,
		                            (s.values[i - 1] - s.values[i + 1]) * float(dx)) /
		                  ((width * float(dx)) * float(NativeFocusTransitions::wrappedDifference(center, right)));
		int32_t sum = int32_t(uint32_t(left) + uint32_t(center));
		int32_t result = NativeFocusTransitions::nativeFloatToInt(
			std::fma(curvature, float(sum), -(s.maximumValue - s.values[i - 1]) / float(dx)) /
			(curvature + curvature));
		int32_t lower = s.direction == 1 ? left : right;
		int32_t upper = s.direction == 1 ? right : left;
		/* Original clamp gives its upper bound priority even for reversed bounds. */
		if (result > upper) result = upper;
		else if (result < lower) result = lower;
		return result;
	}
	static bool adjust(State &s, float threshold)
	{
		if (!valid(s.count)) return false;
		auto sub = NativeFocusTransitions::wrappedDifference;
		auto abs = NativeFocusTransitions::nativeMagnitude;
		int32_t d02 = sub(s.maximumIndex, s.thirdIndex), d01 = sub(s.maximumIndex, s.secondIndex);
		bool boundary = s.direction == 2 && s.positions[s.count] == 0 && sub(s.count, s.maximumIndex) < 2;
		bool adjacent = (abs(d02) == 1 && abs(d01) == 1) || (d01 == 1 && d02 == 2) ||
		                ((s.thirdIndex & s.secondIndex) == -1);
		if (!s.alternate || !boundary || adjacent) return true;
		int32_t candidate = s.secondIndex;
		if (abs(d01) == 1 || candidate == -1) {
			candidate = s.thirdIndex;
			if (abs(d02) == 1 || candidate == -1) return true;
		}
		if (!valid(s.maximumIndex) || !valid(candidate)) return false;
		if (!(s.values[s.maximumIndex] / s.values[candidate] > threshold))
			s.maximumIndex = candidate;
		return true;
	}
};
} // namespace libcamera::caihong

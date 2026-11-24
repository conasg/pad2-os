/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_transitions.h"
#include <array>
#include <optional>

namespace libcamera::caihong {

/* Original stop/eligibility/peak/decrease helpers +0xa6508/+0xa69bc/
 * +0xa2040/+0xa3b48. Inputs are native logical samples and decoded tuning.
 * No image acquisition, actuator commands or Linux refocus policy here.
 */
struct NativeFocusSearchPredicates {
	struct State {
		int32_t count, direction, minimum, maximum, maximumIndex, peakIndex;
		int32_t decreaseCount, disturbances, compensationIndex;
		uint32_t input8, lowContrast, alternate, lls, dark;
		uint8_t lightLevel;
		float maximumValue, minimumValue, smallMaximum, smallMinimum;
		uint32_t reconsiderTrend, previousCurve, confirmedDrop;
		std::array<int32_t, 100> positions, trends;
		std::array<float, 100> values, ratios;
	};
	struct Configuration {
		int32_t highBoundary, firstBoundary, lowBoundary, reverseBoundary;
		int32_t decreaseLimit;
		float eligibilityRatio, eligibilityLowCompensation;
		float increasing, decreasing, uncertainLow, uncertainHigh;
		float peakDrop, ordinaryDrop, disturbedDrop, alternateDrop;
		float slope, directionCompensation, llsDrop;
	};
	static bool lt(float a, float b) { return !(a >= b); }
	static bool le(float a, float b) { return !(a > b); }
	static bool validIndex(int32_t i) { return i >= 0 && i < 100; }
	static std::optional<bool> stop(const State &s, const Configuration &c, int32_t index)
	{
		if (!validIndex(index)) return std::nullopt;
		int32_t position = s.positions[index], first = s.positions[0];
		if (s.direction == 1)
			return (position >= c.highBoundary && uint32_t(first) <= uint32_t(c.firstBoundary)) ||
			       (position >= s.maximum && first < c.highBoundary);
		if (s.direction == 2)
			return (uint32_t(position) <= uint32_t(c.lowBoundary) && first >= c.highBoundary) ||
			       (position <= s.minimum && first > c.reverseBoundary);
		return false;
	}
	static std::optional<bool> eligible(const State &s, const Configuration &c)
	{
		if (!validIndex(s.count)) return std::nullopt;
		float threshold = c.eligibilityRatio;
		if (s.positions[s.count] <= c.reverseBoundary && s.direction == 2 && s.lightLevel)
			threshold -= c.eligibilityLowCompensation;
		if (s.minimumValue / s.maximumValue >= threshold)
			return stop(s, c, s.count);
		return false;
	}
	static std::optional<bool> decrease(State &s, const Configuration &c)
	{
		if (s.decreaseCount >= c.decreaseLimit && !s.input8 && !s.lightLevel)
			return true;
		if (!validIndex(s.count) || !validIndex(s.maximumIndex)) return std::nullopt;
		float threshold;
		if (s.input8) threshold = c.alternateDrop;
		else if (s.disturbances) threshold = c.disturbedDrop;
		else {
			float adjustment = s.compensationIndex == 7 ? 0.0f :
				float(NativeFocusTransitions::wrappedDifference(s.decreaseCount, 3)) *
				float(0.01 * double(c.slope));
			threshold = (s.direction == 1 ? c.directionCompensation + c.ordinaryDrop : c.ordinaryDrop) - adjustment;
		}
		float ratio = s.values[s.count] / s.values[s.maximumIndex];
		if (s.lls && ratio > c.llsDrop * c.llsDrop) return false;
		if (s.disturbances > 2) return false;
		if (le(ratio, threshold)) {
			if ((s.lowContrast && s.alternate) || s.dark || s.lls) {
				s.reconsiderTrend = 1;
				s.previousCurve = 2;
			} else {
				s.confirmedDrop = 1;
				return true;
			}
		}
		return false;
	}
	static std::optional<bool> peak(State &s, const Configuration &c)
	{
		int32_t n = s.count;
		if (n < 3 || !validIndex(n)) return std::nullopt;
		bool shape = false;
		int32_t middle = s.trends[n - 1];
		if (s.trends[n] == 3 || middle == 3 || s.trends[n - 2] == 3) {
			if (middle != 3) {
				bool increasing = true, decreasing = true, uncertain = true;
				shape = true;
				for (int i = 0; i < 3; ++i) {
					int32_t k = n - i, trend = s.trends[k];
					if (trend == 1) increasing = s.ratios[k] >= c.increasing;
					else if (trend == 2) decreasing = le(s.ratios[k], c.decreasing);
					else if (i == 0 && trend == 3) uncertain = le(s.ratios[k], c.uncertainHigh);
					else if (i == 2 && trend == 3) uncertain = s.ratios[k] >= c.uncertainLow;
					if (!increasing || !decreasing || !uncertain) shape = false;
				}
			} else if (!s.disturbances &&
			           ((le(s.ratios[n - 1], c.uncertainHigh) && le(s.ratios[n], c.decreasing)) ||
			            (s.ratios[n - 1] >= c.uncertainLow && s.ratios[n - 2] >= c.increasing))) {
				shape = true;
			} else {
				shape = le(s.ratios[n], c.decreasing) && s.ratios[n - 2] >= c.increasing;
			}
		} else if (middle == 2) {
			shape = le(s.ratios[n], c.decreasing) &&
			        (le(s.ratios[n - 1], c.decreasing) || s.ratios[n - 2] >= c.increasing);
		} else if (middle == 1) {
			shape = !lt(s.ratios[n - 2], c.increasing) &&
			        !(lt(s.ratios[n - 1], c.increasing) && s.ratios[n] > c.decreasing);
		}
		if (s.maximumIndex < n - 3 || !shape) return false;
		float ratio = s.values[n] / s.maximumValue;
		int32_t localMaximumIndex = 0, distance = 0;
		for (int i = 0; i < 4; ++i) {
			if (s.values[n - i] > s.smallMaximum) {
				localMaximumIndex = n - i;
				s.smallMaximum = s.values[n - i];
				distance = i;
			}
		}
		for (int i = 0; i < 4; ++i)
			if (lt(s.values[n - i], s.smallMinimum)) s.smallMinimum = s.values[n - i];
		if (localMaximumIndex == s.maximumIndex && distance && distance != 3)
			s.peakIndex = s.maximumIndex;
		if (ratio > c.peakDrop) return false;
		if ((s.lowContrast && s.alternate) || s.dark || s.lls) {
			s.previousCurve = 0;
			s.reconsiderTrend = 1;
			return false;
		}
		return true;
	}
};
} // namespace libcamera::caihong

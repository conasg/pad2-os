/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_transitions.h"
#include <array>
#include <optional>
namespace libcamera::caihong {
/* Original HCUpdateFv +0xa02b4. The owner increments count after publication;
 * this routine writes the current slot but does not advance it. History
 * exhaustion delegates the original converge operation before resetting state.
 */
struct NativeFocusHistory {
	struct State {
		int32_t count, current, maximumIndex, secondIndex, thirdIndex, minimumIndex;
		uint32_t wait, status, phase128, reversed, accepted;
		int32_t peakIndex;
		uint32_t reconsider, disturbances, decreaseCount, boundaryCount, lastDisturbance, lastIncrease;
		float value, maximumValue, minimumValue, smallMaximum, smallMinimum;
		uint32_t fakePeaks;
		uint8_t lightLevel;
		uint32_t field1868, field1872, confirmedDrop, field1912, field1916;
		std::array<uint32_t, 9> flags;
		uint32_t curveHistory, previousCurveHistory, field1964, hsfValue;
		bool hsfPresent;
		std::array<int32_t, 100> positions, trends;
		std::array<float, 100> values, ratios;
	};
	struct Configuration {
		float increasing, decreasing, hsfDrop;
		uint32_t hsfEnabled;
		int32_t boundary;
	};
	template<class Backend>
	static std::optional<bool> update(State &s, const Configuration &c, Backend &b)
	{
		if (s.wait) { --s.wait; return false; }
		if (s.count >= 100) {
			s.status = 3;
			if (!b.converge(s)) return std::nullopt;
			s.count = 0; s.disturbances = 0;
			s.phase128 = s.reversed = s.accepted = s.reconsider = 0;
			s.peakIndex = -1;
			s.decreaseCount = s.boundaryCount = s.lastDisturbance = s.lastIncrease = 0;
			s.maximumValue = s.smallMaximum = 0;
			s.minimumValue = s.smallMinimum = std::numeric_limits<float>::max();
			s.fakePeaks = 0; s.lightLevel = 0;
			s.field1868 = s.field1872 = s.confirmedDrop = s.field1912 = s.field1916 = 0;
			s.maximumIndex = s.secondIndex = s.thirdIndex = -1;
			s.flags.fill(0);
			s.curveHistory = s.previousCurveHistory = s.field1964 = 0;
			return false;
		}
		if (s.count < 0 || s.secondIndex < -1 || s.secondIndex >= 100 ||
		    s.thirdIndex < -1 || s.thirdIndex >= 100) return std::nullopt;
		int32_t n = s.count;
		if (s.value == 0) s.value = 0.001f;
		s.values[n] = s.value; s.positions[n] = s.current;
		if (!n) { s.trends[n] = 0; s.ratios[n] = -1; }
		else {
			float ratio = s.value / s.values[n - 1];
			s.ratios[n] = ratio;
			if (s.hsfPresent && c.hsfEnabled && s.hsfValue && !(ratio >= c.hsfDrop)) {
				s.values[n] = s.values[n - 1]; s.ratios[n] = ratio = 1;
			}
			if (ratio >= c.increasing) {
				s.trends[n] = 1; s.lastIncrease = uint32_t(n); s.decreaseCount = 0;
			} else if (!(ratio > c.decreasing)) {
				s.trends[n] = 2; ++s.decreaseCount;
			} else s.trends[n] = 3;
			if (!(ratio > 1) && uint32_t(s.positions[n]) <= uint32_t(c.boundary)) ++s.boundaryCount;
		}
		float v = s.values[n];
		if (!(s.maximumValue > v)) {
			s.maximumValue = v;
			s.thirdIndex = s.secondIndex; s.secondIndex = s.maximumIndex; s.maximumIndex = n;
		} else if (s.secondIndex != -1 && !(s.values[s.secondIndex] > v)) {
			s.thirdIndex = s.secondIndex; s.secondIndex = n;
		} else if (s.thirdIndex != -1 && !(s.values[s.thirdIndex] > v)) {
			s.thirdIndex = n;
		}
		if (s.minimumValue >= v) { s.minimumValue = v; s.minimumIndex = n; }
		s.accepted = 1;
		return true;
	}
};
} // namespace libcamera::caihong

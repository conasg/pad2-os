/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cstdint>
#include <optional>

namespace libcamera::caihong {

/* Original HCProcessCurveStatus +0xa4554, without diagnostic logging.
 * Eligibility/stop checks, peak adjustment and fine interpolation remain
 * explicit backend operations. No new thresholds or movement policy.
 */
struct NativeFocusCurveAction {
	struct State {
		uint32_t curve, sampleCount;
		int32_t direction, current, minimum, maximum, coarseStep;
		uint32_t reversed;
		int32_t peakIndex, maximumIndex, disturbances, lowPositionCount;
		uint32_t lowContrast, regionTwoOrThree;
		uint8_t lightLevel;
		float smallMinimum, smallMaximum;
		bool hasHsf;
		uint32_t hsfValid;
		int32_t confidence, hsfPosition, status;
		std::array<int32_t, 100> positions;
		std::array<float, 100> ratios;
	};
	struct Configuration {
		uint32_t hsfEnabled;
		int32_t confidenceThreshold, minimumConfidence;
		int32_t highBoundary, crossingBoundary, lowBoundary, firstBoundary;
		int32_t disturbanceLimit;
		float lightRatio;
	};
	template<class Backend>
	static std::optional<int32_t> process(State &s, const Configuration &c, Backend &b)
	{
		auto eligibleValue = b.eligible(s);
		if (!eligibleValue) return std::nullopt;
		bool eligible = *eligibleValue;
		bool confidence = s.hasHsf && c.hsfEnabled && s.hsfValid &&
		                  s.confidence > c.confidenceThreshold;
		auto converge = [&](int32_t method, int32_t position, int32_t status) -> std::optional<int32_t> {
			s.status = status;
			return b.converge(s, method, position) ? std::optional<int32_t>(1) : std::nullopt;
		};
		auto finish = [&]() -> std::optional<int32_t> {
			s.status = 2;
			auto fine = b.needFine(s);
			if (!fine) return std::nullopt;
			return b.converge(s, *fine, -1) ? std::optional<int32_t>(1) : std::nullopt;
		};
		auto reverse = [&](int32_t method) -> std::optional<int32_t> {
			return b.reverse(s, method) ? std::optional<int32_t>(1) : std::nullopt;
		};
		if (!s.curve) return finish();
		if (s.curve == 2) {
			if (eligible)
				return confidence ? converge(0, s.hsfPosition, 2) : converge(0, -1, 3);
			if (s.reversed) return finish();
			if (!confidence) return reverse(0);
			s.status = 2;
			auto fine = b.needFine(s);
			if (!fine) return std::nullopt;
			return b.converge(s, *fine, s.hsfPosition) ? std::optional<int32_t>(1) : std::nullopt;
		}
		if (s.curve != 1 && s.curve != 3 && s.curve != 4)
			return 0;
		uint32_t index = s.sampleCount;
		if (index >= s.positions.size()) return std::nullopt;
		auto stopped = b.stopCondition(s, int32_t(index));
		if (!stopped) return std::nullopt;
		int32_t direction = s.direction;
		bool spans = direction == 1 ?
			(s.positions[index] >= c.crossingBoundary && s.positions[0] < 21) :
			direction == 2 ? (s.positions[0] >= c.crossingBoundary && s.positions[index] < 21) : false;
		bool allowReverse = *stopped && !s.reversed &&
		                    (eligible || (s.peakIndex == -1 && !spans));
		bool atBoundary = direction == 1 ? s.current >= s.maximum :
		                  direction == 2 ? s.current <= s.minimum : false;
		bool recentMaximum = s.maximumIndex == int32_t(index);
		if (!recentMaximum && s.maximumIndex == int32_t(index) - 1) {
			if (s.maximumIndex < 0) return std::nullopt;
			recentMaximum = !(s.ratios[s.maximumIndex] >= 0.99f);
		}
		float ratio = s.smallMinimum / s.smallMaximum;
		if (s.lightLevel && eligible && ratio > c.lightRatio)
			s.peakIndex = -1;
		if (allowReverse && s.curve != 1 && s.disturbances >= c.disturbanceLimit)
			return reverse(0);
		direction = s.direction;
		bool crossed = direction == 2 ?
			(s.positions[index] <= c.lowBoundary && s.positions[0] >= c.highBoundary) :
			direction == 1 ? (s.positions[index] >= c.highBoundary && s.positions[0] <= c.firstBoundary) : false;
		if (eligible && crossed && s.regionTwoOrThree)
			return converge(0, -1, 3);
		if (!atBoundary) {
			if (confidence && s.confidence >= c.minimumConfidence)
				return converge(0, s.hsfPosition, 2);
			return b.move(s, s.current, direction, s.coarseStep, 1) ? std::optional<int32_t>(1) : std::nullopt;
		}
		if (confidence) return converge(0, s.hsfPosition, 2);
		if (recentMaximum && int32_t(index) >= 4 && s.direction == 2 &&
		    s.lowPositionCount <= 1 && !s.lowContrast) {
			if (!b.adjustPeak(s)) return std::nullopt;
			return converge(0, -1, 2);
		}
		if (allowReverse) return reverse(1);
		if (!eligible || s.peakIndex != -1) {
			if (!b.adjustPeak(s)) return std::nullopt;
			return finish();
		}
		return converge(0, -1, 3);
	}
};
} // namespace libcamera::caihong

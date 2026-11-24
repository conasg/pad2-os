/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_steps.h"
#include "caihong_af_native_peak_position.h"
#include "caihong_af_native_history.h"
namespace libcamera::caihong {
/* Original fine-range calculation +0xa7d10 and fine-search setup +0xa7aa0.
 * Decoded OEM tables/parameters supplied by caller. No lens I/O or new tuning.
 */
struct NativeFocusFine {
	struct Configuration {
		NativeFocusSteps::Configuration steps;
		int32_t spanMultiplier;
		float alternateScale, shapeScale, shapeOffset;
	};
	struct Range { int32_t start, end; };
	static int32_t clamp(int32_t v, int32_t low, int32_t high)
	{
		return v > high ? high : v < low ? low : v;
	}
	static unsigned zone(int32_t p, const FocusStepTable &t)
	{
		unsigned i = 0;
		while (i < 4 && p < t.thresholds[i]) ++i;
		return i;
	}
	static int32_t add(int32_t a, int32_t b)
	{
		return std::bit_cast<int32_t>(uint32_t(a) + uint32_t(b));
	}
	static std::optional<Range> range(const NativeFocusPeakPosition::State &s,
	                                 const Configuration &c, int32_t low, int32_t high,
	                                 int32_t requested)
	{
		int32_t target = requested;
		if (target < 0) {
			auto best = NativeFocusPeakPosition::best(s);
			if (!best) return std::nullopt;
			target = *best;
		}
		const auto &table = s.alternate ? c.steps.alternate : c.steps.ordinary;
		int32_t step = table.coarse[zone(target, table)];
		int32_t twice = std::bit_cast<int32_t>(uint32_t(step) * 2u);
		if (target == high) return Range{target, NativeFocusTransitions::wrappedDifference(target, twice)};
		if (target == low) return Range{target, add(target, twice)};
		int32_t i = s.maximumIndex;
		// At index zero the original ultimately selects the simple range.
		// Take that explicit branch without its redundant previous-slot read.
		if (i < 0 || i >= 100 || s.count < 0 || s.count >= 100 ||
		    (i < s.count && i + 1 >= 100)) return std::nullopt;
		auto sub = NativeFocusTransitions::wrappedDifference;
		auto abs = NativeFocusTransitions::nativeMagnitude;
		int32_t peak = s.positions[i];
		if (!i) {
			int32_t start = s.direction == 2 ? sub(peak, step) : add(peak, step);
			int32_t end = s.direction == 2 ? add(peak, step) : sub(peak, step);
			return Range{clamp(start, low, high), clamp(end, low, high)};
		}
		int32_t left = abs(sub(peak, s.positions[i - 1]));
		int32_t right = i < s.count ? abs(sub(peak, s.positions[i + 1])) : left;
		int32_t start, end;
		if (left < step || right < step) {
			start = s.direction == 2 ? sub(peak, step) : add(peak, step);
			end = s.direction == 2 ? add(peak, step) : sub(peak, step);
		} else {
			unsigned k = zone(peak, table);
			int32_t coarse = table.coarse[k], fine = table.fine[k];
			int32_t product = std::bit_cast<int32_t>(uint32_t(c.spanMultiplier) * uint32_t(fine));
			int32_t denominator = std::bit_cast<int32_t>(2u * uint32_t(coarse));
			float span = std::fmax(float(product) / float(denominator),
			                       ((c.shapeOffset + c.shapeOffset) + c.shapeScale) * 0.5f);
			float slope = (span - c.shapeOffset) / c.shapeScale;
			float before = 0, after = 0;
			if (s.direction == 1 || s.direction == 2) {
				bool preceding = s.direction == 1 ? target <= peak : target < peak;
				float distance = float(preceding ? sub(peak, target) : sub(target, peak));
				float divisor = float(s.direction == 1 ? (preceding ? left : right) : (preceding ? right : left));
				float adjustment = (slope * distance) / divisor;
				before = preceding ? adjustment + span : span - adjustment;
				after = preceding ? span - adjustment : adjustment + span;
			}
			if (s.alternate) { before /= c.alternateScale; after /= c.alternateScale; }
			float p = float(peak);
			if (s.direction == 2) {
				start = NativeFocusTransitions::nativeFloatToInt(p - std::fma(before, float(right), float(fine)));
				end = NativeFocusTransitions::nativeFloatToInt(std::fma(after, float(left), p));
			} else {
				start = NativeFocusTransitions::nativeFloatToInt(std::fma(after, float(right), float(fine) + p));
				end = NativeFocusTransitions::nativeFloatToInt(std::fma(-before, float(left), p));
			}
		}
		return Range{clamp(start, low, high), clamp(end, low, high)};
	}
	struct StartState {
		NativeFocusHistory::State history;
		int32_t start, end, destination, direction, phase;
	};
	template<class Backend>
	static bool begin(StartState &s, int32_t requested, Backend &b)
	{
		if (!b.calculateRange(s, requested)) return false;
		s.destination = s.start;
		s.direction = s.start < s.end ? 1 : 2;
		s.phase = 1;
		if (!b.returnToStart(s)) return false;
		auto &h = s.history;
		h.count = 0; h.disturbances = 0; h.reconsider = 0;
		h.decreaseCount = h.boundaryCount = h.lastDisturbance = h.lastIncrease = 0;
		h.fakePeaks = 0; h.phase128 = h.reversed = h.accepted = 0; h.peakIndex = -1;
		h.maximumValue = h.smallMaximum = 0;
		h.minimumValue = h.smallMinimum = std::numeric_limits<float>::max();
		h.lightLevel = 0;
		h.maximumIndex = h.secondIndex = h.thirdIndex = -1;
		h.field1868 = h.field1872 = h.curveHistory = h.previousCurveHistory = h.field1912 = h.field1916 = 0;
		return true;
	}
};
} // namespace libcamera::caihong

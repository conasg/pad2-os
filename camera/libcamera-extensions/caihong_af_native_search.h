/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <bit>
#include <cstdint>

namespace libcamera::caihong {

/* Original HCCoarseSearch +0x9c7f0 and HCFineSearch +0x9f34c.
 * Curve evaluation/actions, sample-history update and peak/reverse operations
 * remain explicit dependencies; this is not a complete portable search graph.
 */
struct NativeFocusSearch {
	struct State {
		uint32_t sampleCount, input8;
		int32_t fineMode, current, direction, coarseStep, fineStep, fineBoundary;
		uint32_t stable, lowContrast, hsf, alternate, lls, reversed, trendOverride;
		int32_t phase, status, curve, previousCurve, peakIndex, maximumIndex;
		uint32_t disturbances, fakePeaks;
		int32_t lastDisturbance, curveHistory, previousCurveHistory;
		std::array<int32_t, 100> positions, trends;
		std::array<float, 100> values, ratios;
	};
	struct Configuration {
		float normalDrop, fineDrop, llsDrop, retainDecrease, earlyDropRatio;
	};
	template<class Backend>
	static bool fine(State &s, const Configuration &c, Backend &b)
	{
		auto accepted = b.updateValue(s);
		if (!accepted) return false;
		if (!*accepted) return true;
		if (s.sampleCount >= s.positions.size()) return false;
		bool peak = (s.direction == 1 && s.positions[s.sampleCount] > s.fineBoundary) ||
		            (s.direction == 2 && s.positions[s.sampleCount] < s.fineBoundary);
		if (!peak && s.sampleCount) {
			float ratio = s.ratios[s.sampleCount];
			// Native FCMP LT/LE include unordered comparisons.
			peak = s.fineMode == 2 ? !(ratio >= 1.0f) :
			       !(ratio > (s.alternate ? c.normalDrop : c.fineDrop));
		}
		if (peak) {
			s.status = 2;
			return b.goToPeak(s, 0, -1);
		}
		return b.move(s, s.current, s.direction, s.fineStep, 1);
	}
	template<class Backend>
	static bool coarse(State &s, const Configuration &c, Backend &b)
	{
		// Native snapshots the sample index BEFORE HCUpdateFv.
		uint32_t index = s.sampleCount;
		auto accepted = b.updateValue(s);
		if (!accepted) return false;
		if (!*accepted) return true;
		if (!s.stable && s.lowContrast) {
			b.resetUnstable(s);
			return true;
		}
		if (s.hsf) {
			s.phase = 2;
			return true;
		}
		if (index >= s.positions.size()) return false;
		if (index == 2 && !s.alternate && !s.input8) {
			float threshold = s.lls ? c.llsDrop : c.normalDrop;
			if (s.trends[2] == 2 && !(s.ratios[2] > threshold) &&
			    s.trends[1] == 2 && !(s.ratios[1] > threshold) &&
			    !(s.values[2] / s.values[0] > c.earlyDropRatio)) {
				if (!s.reversed)
					return b.reverse(s, 0);
				s.status = 2;
				auto choice = b.choosePeak(s);
				return choice && b.goToPeak(s, *choice, -1);
			}
			return b.move(s, s.current, s.direction, s.coarseStep, 1);
		}
		if (index < 3)
			return b.move(s, s.current, s.direction, s.coarseStep, 1);
		uint32_t triple = uint32_t(s.trends[index]) +
		                  10u * uint32_t(s.trends[index - 1]) +
		                  100u * uint32_t(s.trends[index - 2]);
		bool selected = false;
		bool reconsider = s.trendOverride != 0;
		s.trendOverride = 0;
		if (reconsider && s.previousCurve == 2) {
			if (!(s.ratios[index] >= c.retainDecrease)) {
				s.curve = 2;
				selected = true;
			}
		} else if (reconsider && !s.previousCurve &&
		           (!(s.ratios[index] >= c.normalDrop) || triple == 222)) {
			s.curve = 0;
			selected = true;
		}
		if (!selected) {
			switch (triple) {
			case 111: case 113: case 131: case 311:
				s.curve = 1;
				break;
			case 112: case 122: case 123: case 132: case 312: {
				auto valid = b.checkPeak(s);
				if (!valid) return false;
				s.curve = *valid ? 0 : 3;
				if (!*valid) ++s.fakePeaks;
				break;
			}
			case 121: case 211: case 212: case 213: case 221: case 231: case 321:
				if (triple == 121 || triple == 211 || triple == 212 || triple == 221) {
					s.lastDisturbance = std::bit_cast<int32_t>(index);
					s.peakIndex = -1;
					++s.disturbances;
				}
				s.curve = 4;
				break;
			case 133: case 233: case 313: case 323: case 331: case 332: case 333:
				s.curve = 3;
				break;
			case 222: case 223: case 232: case 322: {
				auto decreasing = b.checkDecrease(s);
				if (!decreasing) return false;
				s.curve = !*decreasing ? 3 :
				          (s.peakIndex != s.maximumIndex ? 2 : 0);
				break;
			}
			default: s.curve = 4; break;
			}
		}
		s.previousCurveHistory = s.curveHistory;
		s.curveHistory = std::bit_cast<int32_t>(triple);
		return b.curveAction(s);
	}
};
} // namespace libcamera::caihong

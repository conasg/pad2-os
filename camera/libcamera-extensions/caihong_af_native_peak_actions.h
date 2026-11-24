/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_transitions.h"
#include <array>
#include <optional>
#include <span>

namespace libcamera::caihong {

/* Original HCNeedFineSearch (+0xa18f0), HCConverge (+0xa137c) and reverse
 * setup (+0xa1cf0). Remaining peak interpolation/fine-search backend operations
 * are explicit; positions are native logical units, never actuator DACs.
 */
struct NativeFocusPeakActions {
	struct State {
		int32_t current, direction, coarseStep, minimum, maximum, destination;
		int32_t maximumIndex, phase, status, fallbackPosition;
		uint32_t regionOne, valueReady;
		std::array<int32_t, 100> positions;
	};
	static std::optional<int32_t> needFine(State &s, int32_t &tableIndex,
	                                      std::span<const int32_t> table)
	{
		if (s.maximumIndex < 0 || uint32_t(s.maximumIndex) >= s.positions.size() ||
		    tableIndex < 0)
			return std::nullopt;
		if (tableIndex >= 12)
			tableIndex = 11;
		if (uint32_t(tableIndex) >= table.size())
			return std::nullopt;
		if (uint32_t(s.positions[s.maximumIndex]) < uint32_t(table[tableIndex]) &&
		    !s.regionOne)
			return 0;
		s.phase = 1;
		return 1;
	}
	template<class Backend>
	static bool converge(State &s, int32_t method, int32_t requestedPosition, Backend &b)
	{
		if (s.status == 3) {
			s.valueReady = 1;
			s.destination = requestedPosition >= 0 ? requestedPosition : s.fallbackPosition;
			return b.returnToDestination(s, 1);
		}
		if (s.status != 2)
			return true;
		if (!method) {
			s.valueReady = 1;
			if (requestedPosition < 0) {
				auto peak = b.bestPosition(s);
				if (!peak) return false;
				requestedPosition = *peak;
			}
			s.destination = requestedPosition;
			return b.returnToDestination(s, 1);
		}
		s.status = 1;
		return b.fineSearch(s, requestedPosition);
	}
	struct ReverseConfiguration { int32_t middlePosition, lowMultiplier, highMultiplier; };
	static int32_t add(int32_t a, int32_t b)
	{
		return std::bit_cast<int32_t>(uint32_t(a) + uint32_t(b));
	}
	static int32_t multiply(int32_t a, int32_t b)
	{
		return std::bit_cast<int32_t>(uint32_t(a) * uint32_t(b));
	}
	template<class Backend>
	static bool reverse(State &s, const ReverseConfiguration &c, int32_t method, Backend &b)
	{
		if (s.maximumIndex < 0 || uint32_t(s.maximumIndex) >= s.positions.size())
			return false;
		int32_t peak = s.positions[s.maximumIndex];
		int32_t oldDirection = s.direction;
		b.resetReverse(s);
		s.direction = oldDirection == 1 ? 2 : 1;
		if (method == 1) {
			s.destination = s.current;
		} else if (!method) {
			int32_t multiplier = s.current >= c.middlePosition ? c.highMultiplier : c.lowMultiplier;
			if (!b.steps(s, peak, oldDirection == 1 ? 1 : 2, multiplier))
				return false;
			int32_t distance = multiply(s.coarseStep, multiplier);
			if (s.direction == 1) {
				int32_t destination = NativeFocusTransitions::wrappedDifference(peak, distance);
				if (destination <= s.maximum &&
				    destination > NativeFocusTransitions::wrappedDifference(s.maximum, multiply(2, s.coarseStep)))
					destination = NativeFocusTransitions::wrappedDifference(s.maximum, multiply(3, s.coarseStep));
				s.destination = destination <= s.maximum ? destination : s.maximum;
			} else {
				int32_t destination = add(peak, distance);
				if (s.direction == 2 && destination >= s.minimum &&
				    destination < add(s.minimum, multiply(2, s.coarseStep)))
					destination = add(s.minimum, multiply(3, s.coarseStep));
				s.destination = destination >= s.minimum ? destination : s.minimum;
			}
		}
		return b.returnToDestination(s, 0);
	}
};
} // namespace libcamera::caihong

/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <span>

namespace libcamera::caihong {

/* Original HAF PreProcess +0x567d0. Region selection, overlap measurement and
 * ROI reset/trigger operations are explicit backend calls. Queue bounds are
 * checked rather than reproducing invalid native reads.
 */
struct NativeFocusPreprocess {
	struct Region {
		uint32_t type;
		std::array<uint32_t, 4> kindOne, kindTwo, kindThree;
	};
	struct State {
		uint32_t currentPosition, previousPosition, firstFlag, skipped;
		std::array<uint32_t, 4> rectangle, previousRectangle;
		uint32_t previousType;
		int8_t skipCount;
		uint32_t field164;
		uint16_t publishedPosition;
	};
	template<class Backend>
	static bool process(State &s, std::span<const uint16_t> queue, Backend &backend)
	{
		s.previousPosition = s.currentPosition;
		if (!backend.selectRegion(s))
			return false;
		auto region = backend.region();
		s.rectangle = {};
		switch (region.type) {
		case 1: s.rectangle = region.kindOne; break;
		case 2: s.rectangle = region.kindTwo; break;
		case 3: s.rectangle = region.kindThree; break;
		default: break;
		}
		int8_t skip = 0;
		if (s.firstFlag) {
			s.previousRectangle = s.rectangle;
		} else if (s.previousType == region.type) {
			// Native FCMP/CSET LT includes unordered comparisons.
			bool changed = !(backend.overlap(s.rectangle, s.previousRectangle) >= 0.25f);
			skip = s.skipCount <= int(changed) ? int8_t(changed) : s.skipCount;
		}
		s.skipped = 0;
		if (s.field164)
			skip = 0;
		if (skip >= 1) {
			int8_t remaining = int8_t(skip - 1);
			if (s.skipCount) {
				if (size_t(remaining) >= queue.size())
					return false;
				s.currentPosition = queue[size_t(remaining)];
				s.publishedPosition = uint16_t(s.currentPosition);
			}
			s.skipCount = remaining;
			s.skipped = 1;
		}
		if (!backend.roiTrigger(s))
			return false;
		s.previousType = backend.region().type;
		s.previousRectangle = s.rectangle;
		return true;
	}
};
} // namespace libcamera::caihong

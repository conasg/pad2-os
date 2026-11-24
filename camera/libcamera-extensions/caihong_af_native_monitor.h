/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace libcamera::caihong {

/* Original secondary-monitor aggregation (+0xc050c) and primary/secondary
 * selection (+0x455e8). Callers must run the original-equivalent watchers
 * first. These combiners alone do not implement refocus monitoring.
 * Keep flags as integers: the native confidence == 1 branch is intentional.
 */
struct NativeFocusMonitor {
	struct Channel {
		uint32_t changed, trigger, stable, confidence;
	};
	struct Secondary {
		uint32_t sceneChanged, exposureChanged, trigger, stable, reserved, confidence;
	};
	struct Primary {
		uint32_t trigger, stable, confidence;
	};
	struct Result {
		uint32_t sceneChanged, exposureChanged, trigger, stable;
		uint32_t depthStable, confidence;
	};

	static Secondary secondary(const Channel &aec, const Channel &motion,
	                           const Channel &roi)
	{
		return { uint32_t((motion.changed | roi.changed) != 0),
			 uint32_t(aec.changed != 0),
			 uint32_t((motion.confidence && motion.trigger) ||
				  (aec.confidence && aec.trigger) ||
				  (roi.confidence && roi.trigger)),
			 uint32_t(motion.stable && aec.stable && roi.stable), 0, 1 };
	}

	static Result combine(const Primary &p, const Secondary &s,
	                      uint32_t roiFallbackTrigger)
	{
		uint32_t trigger = s.trigger;
		uint32_t confidence = s.confidence;
		if (p.confidence) {
			confidence = 1;
			trigger = p.trigger;
			if (p.confidence == 1 && !p.trigger)
				trigger = roiFallbackTrigger;
		}
		return { s.sceneChanged, s.exposureChanged, trigger, s.stable,
			 uint32_t(p.stable && p.confidence && p.trigger), confidence };
	}
};

/* Original ROI watcher (+0xbd7c8) after input acquisition.
 * Type debounce is an 8-bit counter; rectangle debounce is a wrapping uint32.
 */
struct NativeFocusRoiMonitor {
	struct Difference { float size, location; };
	static Difference difference(const std::array<uint32_t, 4> &current,
	                             const std::array<uint32_t, 4> &previous,
	                             uint32_t width, uint32_t height)
	{
		// Native W-register multiplication/addition wraps before signed
		// conversion to double, double sqrt and final float32 conversion.
		auto norm = [](uint32_t x, uint32_t y) {
			return float(std::sqrt(double(std::bit_cast<int32_t>(x * x + y * y))));
		};
		float diagonal = norm(width, height);
		float oldSize = norm(previous[2], previous[3]);
		float newSize = norm(current[2], current[3]);
		uint32_t dx = current[0] - (previous[0] + (previous[2] >> 1)) + (current[2] >> 1);
		uint32_t dy = current[1] - (previous[1] + (previous[3] >> 1)) + (current[3] >> 1);
		return { (std::abs(oldSize - newSize) * 100.0f) / diagonal,
			 (norm(dx, dy) * 100.0f) / diagonal };
	}
	static bool stable(Difference d, float locationThreshold, float sizeThreshold)
	{
		// AArch64 FCMP/CSET LT accepts unordered comparisons as well.
		return !(d.location >= locationThreshold) && !(d.size >= sizeThreshold);
	}
	struct State {
		int32_t previousType;
		uint8_t typeCount;
		uint32_t stableCount;
		std::array<uint32_t, 4> previousRectangle;
	};
	struct Output {
		uint32_t typeChanged, rectangleStable;
		NativeFocusMonitor::Channel channel;
	};
	static Output process(State &s, int32_t type,
	                      const std::array<uint32_t, 4> &rectangle,
	                      uint8_t threshold, bool rectangleStable)
	{
		s.typeCount = s.previousType == type ? 0 : uint8_t(s.typeCount + 1u);
		uint32_t changed = threshold < s.typeCount;
		if (changed) {
			s.typeCount = 0;
			s.previousType = type;
		}
		s.stableCount = rectangleStable ? s.stableCount + 1u : 0;
		s.previousRectangle = rectangle;
		uint32_t stable = s.stableCount > threshold;
		return { changed, stable, { changed, changed, stable, 1 } };
	}
};
} // namespace libcamera::caihong

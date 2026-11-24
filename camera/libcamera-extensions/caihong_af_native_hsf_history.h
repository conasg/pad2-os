/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <optional>
namespace libcamera::caihong {
/* Original HSF history append AFA64, motion classification AC988 and stable
 * position ordering AC598. Opaque record words preserve unmodified fields.
 */
struct NativeHsfHistory {
	struct Record {
		std::array<uint32_t,12> words;
		int32_t position() const { return std::bit_cast<int32_t>(words[0]); }
		float focus() const { return std::bit_cast<float>(words[1]); }
		float magnitude() const { return std::bit_cast<float>(words[4]); }
		float variation() const { return std::bit_cast<float>(words[5]); }
		uint32_t noisy() const { return words[10]; }
	};
	struct Information {
		uint32_t noisy, hasCandidate, candidate, field12, noisyCount;
		float noisyFraction;
		uint32_t consecutive;
	};
	struct State {
		std::array<Record,100> raw, sorted;
		uint32_t count, capacity, appendCapacity, sortedCount;
		int32_t currentPosition, previousPosition, positionBeforePrevious;
		uint32_t focusBits, previousFocusBits, focusBeforePreviousBits;
		uint32_t magnitudeBits, previousMagnitudeBits, magnitudeBeforePreviousBits;
		uint32_t variationBits, direction;
		uint64_t frame;
		Information information;
	};
	struct Configuration {
		float absoluteMagnitude, variation, previousMagnitudeMinimum, relativeMagnitude, focusDrop;
		bool includeNoisy;
	};
	static std::optional<bool> classify(State &s, const Configuration &c)
	{
		if (s.count <= 1) return false;
		if (s.capacity > 100) return std::nullopt;
		uint32_t capacity = s.capacity ? s.capacity : 100;
		uint32_t latest = (s.count + capacity - 1u) % capacity;
		uint32_t previous = (capacity + latest - 1u) % capacity;
		auto &now = s.raw[latest]; const auto &before = s.raw[previous];
		float ratio = 0;
		if (now.magnitude() > 0 && before.magnitude() > c.previousMagnitudeMinimum)
			ratio = now.magnitude() / before.magnitude();
		bool quiet = !(ratio > c.relativeMagnitude) && !(now.variation() > c.variation) &&
		             !(now.magnitude() > c.absoluteMagnitude);
		if (!quiet && !(now.focus() / before.focus() >= c.focusDrop)) now.words[10] = 1;
		if (now.noisy() == 1) {
			s.information.noisy = 1; ++s.information.noisyCount;
			if (before.noisy() == 1) ++s.information.consecutive;
		} else {
			s.information.noisy = 0; s.information.consecutive = 0;
		}
		s.information.noisyFraction = float(s.information.noisyCount) / float(s.count);
		return true;
	}
	static bool sort(State &s, const Configuration &c)
	{
		if (!s.capacity || s.capacity > 100) return false;
		uint32_t available = s.count < s.capacity ? s.count : s.capacity;
		uint32_t start = s.count > s.capacity ? (s.capacity + s.count) % s.capacity : 0;
		uint32_t length = 0;
		for (uint32_t n = 0; n < available; ++n) {
			const auto &record = s.raw[(s.capacity + start + n) % s.capacity];
			if (!(record.focus() > 0) || (record.noisy() == 1 && !c.includeNoisy)) continue;
			uint32_t i = length;
			while (i && s.sorted[i - 1].position() > record.position()) --i;
			if (i && s.sorted[i - 1].position() == record.position()) {
				if (record.noisy() != 1) s.sorted[i - 1] = record;
				continue;
			}
			for (uint32_t j = length; j > i; --j) s.sorted[j] = s.sorted[j - 1];
			s.sorted[i] = record; ++length;
		}
		s.sortedCount = length;
		return true;
	}
	template<class Backend>
	static bool append(State &s, Backend &b)
	{
		if (!s.appendCapacity || s.appendCapacity > 100) return false;
		if (s.currentPosition > s.previousPosition) s.direction = 1;
		else if (s.currentPosition < s.previousPosition) s.direction = 2;
		s.magnitudeBeforePreviousBits = s.previousMagnitudeBits;
		s.previousMagnitudeBits = s.magnitudeBits;
		int32_t oldPosition = s.positionBeforePrevious;
		s.positionBeforePrevious = s.currentPosition;
		s.previousPosition = oldPosition;
		auto &r = s.raw[s.count % s.appendCapacity];
		r.words[0] = std::bit_cast<uint32_t>(s.currentPosition); r.words[1] = s.focusBits;
		r.words[4] = s.magnitudeBits; r.words[5] = s.variationBits; r.words[6] = s.direction;
		r.words[8] = uint32_t(s.frame); r.words[9] = uint32_t(s.frame >> 32);
		s.focusBeforePreviousBits = s.previousFocusBits;
		s.previousFocusBits = s.focusBits; ++s.count;
		return b.classify(s);
	}
};
} // namespace libcamera::caihong

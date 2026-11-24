/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_search.h"
#include <array>
#include <cstddef>
#include <optional>
#include <span>
namespace libcamera::caihong {
/* Original HSF information getter +0xb0e64 and HC HSF branch +0x9d888.
 * The HSF producer is separate: this only consumes its recorded/published data.
 */
struct NativeFocusHsf {
	using Information = std::array<std::byte, 28>;
	static std::optional<Information> information(std::span<const std::byte> producer)
	{
		if (producer.size() < 14740) return std::nullopt;
		Information info;
		for (unsigned i = 0; i < info.size(); ++i) info[i] = producer[14712 + i];
		return info;
	}
	struct State {
		NativeFocusSearch::State search;
		int32_t minimum, maximum;
		uint32_t hasCandidate;
		int32_t candidate, candidateCount;
		float confidence;
	};
	struct Configuration { int32_t candidateThreshold; float confidenceThreshold; };
	template<class Backend>
	static bool process(State &s, const Configuration &c, Backend &b)
	{
		uint32_t index = s.search.sampleCount;
		auto accepted = b.updateValue(s);
		if (!accepted) return false;
		if (!*accepted) return true;
		if (index >= 100) return false;
		int32_t trend = s.search.trends[index];
		bool boundary = s.search.direction == 1 ? s.search.current >= s.maximum :
		                s.search.direction == 2 && s.search.current <= s.minimum;
		int32_t maximumIndex = s.search.maximumIndex;
		auto eligible = b.eligible(s);
		if (!eligible) return false;
		auto stop = b.stop(s, int32_t(index));
		if (!stop) return false;
		auto move = [&] { return b.move(s, s.search.current, s.search.direction, s.search.coarseStep, 1); };
		auto reverse = [&] {
			if (!b.reverse(s, 0)) return false;
			s.search.phase = 0;
			return true;
		};
		auto candidate = [&] { s.search.status = 2; return b.converge(s, 0, s.candidate); };
		auto ordinary = [&] {
			s.search.status = 2;
			auto fine = b.needFine(s);
			return fine && b.converge(s, *fine, -1);
		};
		auto fail = [&] { s.search.status = 3; return b.converge(s, 0, -1); };
		if (trend == 3) {
			if (s.hasCandidate && s.candidateCount > c.candidateThreshold) return candidate();
			if (!boundary) return !*eligible || !*stop || s.search.reversed ? move() : reverse();
			return !s.search.reversed ? reverse() : fail();
		}
		if (trend != 2) {
			if (trend != 1 || !boundary) return move();
			if (s.confidence > c.confidenceThreshold) return fail();
			return s.hasCandidate ? candidate() : ordinary();
		}
		if (s.hasCandidate && s.candidateCount > c.candidateThreshold) return candidate();
		if (maximumIndex && !boundary) {
			auto decreased = b.decrease(s);
			if (!decreased) return false;
			return !*decreased || s.search.reversed ? move() : reverse();
		}
		if (!s.search.reversed) return reverse();
		return !(s.confidence > c.confidenceThreshold) ? ordinary() : fail();
	}
};
} // namespace libcamera::caihong

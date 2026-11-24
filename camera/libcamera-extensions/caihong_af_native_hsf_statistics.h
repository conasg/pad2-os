/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
namespace libcamera::caihong {
/* Original HSFCalcGyroMetrics +0xaec7c. Sample channels/count are supplied;
 * this neither invents sensor readings nor supplies a motion/refocus policy.
 */
struct NativeHsfStatistics {
	struct Result {
		float magnitude;
		std::array<float, 3> sums;
		float variationMean;
		std::array<float, 3> deviations;
	};
	static std::optional<Result> calculate(bool valid, uint16_t count,
	                                      const std::array<std::span<const float>, 3> &channels)
	{
		if (!valid || !count || count > 32) return std::nullopt;
		for (auto channel : channels) if (channel.size() < count) return std::nullopt;
		Result r{};
		std::array<float, 3> squares{}, means{};
		for (unsigned i = 0; i < count; ++i)
			for (unsigned c = 0; c < 3; ++c) {
				float v = channels[c][i];
				r.sums[c] += v;
				squares[c] = std::fma(v, v, squares[c]);
			}
		for (unsigned c = 0; c < 3; ++c) {
			means[c] = r.sums[c] / float(count);
			float variance = std::fma(-means[c], means[c], squares[c] / float(count));
			r.deviations[c] = variance >= 0 ? std::sqrt(variance) : 0;
		}
		r.magnitude = std::sqrt(std::fma(means[2], means[2], std::fma(means[1], means[1], means[0] * means[0])));
		r.variationMean = ((r.deviations[0] + r.deviations[1]) + r.deviations[2]) * 0x1.555556p-2f;
		return r;
	}
};
} // namespace libcamera::caihong

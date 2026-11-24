/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace libcamera::caihong {

/*
 * Unsigned 10-bit actuator, increasing macro DAC, no OEM remapping override.
 * Factory calibration must come from the actual module. This converts Android
 * logical positions to electrical DACs, not to physical distance/dioptres.
 */
class FocusLensMap
{
public:
	static std::optional<FocusLensMap> create(int32_t infinityDac, int32_t macroDac,
						float infinityMargin, float macroMargin,
						unsigned int logicalSteps)
	{
		if (infinityDac <= 0 || infinityDac >= macroDac || macroDac > 1023 ||
		    !std::isfinite(infinityMargin) || !std::isfinite(macroMargin) ||
		    infinityMargin < -1.0f || infinityMargin > 0.0f ||
		    macroMargin < 0.0f || macroMargin > 1.0f ||
		    logicalSteps == 0 || logicalSteps > 4096)
			return std::nullopt;

		float span = static_cast<float>(macroDac - infinityDac);
		int32_t start = std::clamp(infinityDac + static_cast<int32_t>(infinityMargin * span), 0, 1023);
		int32_t end = std::clamp(macroDac + static_cast<int32_t>(macroMargin * span), 0, 1023);
		if (start >= end)
			return std::nullopt;
		float increment = static_cast<float>(end - start) / static_cast<float>(logicalSteps);
		float accumulator = static_cast<float>(start);
		FocusLensMap map(logicalSteps);
		for (unsigned int i = 0; i < logicalSteps; ++i) {
			map.positions_[logicalSteps - 1 - i] = static_cast<int32_t>(accumulator);
			accumulator += increment;
		}
		return map;
	}

	std::optional<int32_t> dac(unsigned int logicalPosition) const
	{
		if (logicalPosition >= positions_.size())
			return std::nullopt;
		return positions_[logicalPosition];
	}

	const std::vector<int32_t> &positions() const { return positions_; }

private:
	explicit FocusLensMap(unsigned int steps) : positions_(steps) {}
	std::vector<int32_t> positions_;
};

} /* namespace libcamera::caihong */

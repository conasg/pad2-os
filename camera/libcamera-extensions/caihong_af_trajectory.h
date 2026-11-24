/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once

#include "caihong_af_lens_map.h"
#include "caihong_af_motion.h"

namespace libcamera::caihong {

struct FocusWaypoint {
	unsigned int logical;
	int32_t dac;
};

/*
 * Linux adapter around the recovered mapping/step policy, not an OEM function.
 * Subdivide a search request using native position-dependent coarse steps and
 * an explicit electrical step cap. Caller must supply per-unit calibration,
 * schedule writes, cancel stale plans and associate subsequent image samples.
 * A waypoint is an intended write, never physical-position feedback.
 */
inline std::optional<std::vector<FocusWaypoint>>
focusTrajectory(const FocusLensMap &map, const FocusStepTable &table,
		unsigned int current, unsigned int target, unsigned int maxDacStep)
{
	const auto &positions = map.positions();
	if (current >= positions.size() || target >= positions.size() ||
	    !maxDacStep || maxDacStep > 1023)
		return std::nullopt;
	std::vector<FocusWaypoint> result;
	result.reserve(positions.size());
	while (current != target) {
		FocusDirection direction = target > current ? FocusDirection::Increase : FocusDirection::Decrease;
		auto step = focusSteps(current, direction, 1, table);
		if (!step)
			return std::nullopt;
		unsigned int remaining = target > current ? target - current : current - target;
		unsigned int distance = std::min(remaining, static_cast<unsigned int>(step->coarse));
		unsigned int next = current;
		while (distance) {
			next = target > current ? current + distance : current - distance;
			if (std::abs(positions[next] - positions[current]) <= static_cast<int32_t>(maxDacStep))
				break;
			--distance;
		}
		if (!distance)
			return std::nullopt; /* No representable calibrated step within the cap. */
		result.push_back({ next, positions[next] });
		current = next;
	}
	return result;
}

} /* namespace libcamera::caihong */

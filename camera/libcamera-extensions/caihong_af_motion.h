/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Recovered OnePlus AF motion primitives. No hardware access or AF trigger policy. */
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace libcamera::caihong {

enum class FocusDirection : int32_t {
	Increase = 1,
	Decrease = 2,
};

struct FocusSteps {
	int32_t coarse;
	int32_t fine;
};

struct FocusStepTable {
	std::array<int32_t, 4> thresholds;
	std::array<int32_t, 5> coarse;
	std::array<int32_t, 5> fine;
};

struct LensMove {
	int32_t nextPosition;
	int32_t pendingTarget;
	bool moving;
	int32_t waitFrames;
};

struct DestinationMove {
	int32_t nextPosition;
	int32_t destination;
	int32_t method;
	bool arrives;
	int32_t waitFrames;
};

inline bool signedPosition(int64_t value)
{
	return value >= std::numeric_limits<int32_t>::min() &&
	       value <= std::numeric_limits<int32_t>::max();
}

inline bool validDirection(FocusDirection direction)
{
	return direction == FocusDirection::Increase ||
	       direction == FocusDirection::Decrease;
}

/* All positions and steps are Android logical units, never direct lens DACs. */
inline std::optional<FocusSteps>
focusSteps(int32_t position, FocusDirection direction, int32_t multiplier,
	   const FocusStepTable &table)
{
	if (!validDirection(direction) || multiplier < 0)
		return std::nullopt;
	for (unsigned int i = 1; i < table.thresholds.size(); ++i) {
		if (table.thresholds[i - 1] < table.thresholds[i])
			return std::nullopt;
	}
	for (unsigned int i = 0; i < table.coarse.size(); ++i) {
		if (table.coarse[i] <= 0 || table.fine[i] <= 0)
			return std::nullopt;
	}
	auto zone = [&](int32_t value) {
		unsigned int index = 0;
		while (index < table.thresholds.size() && value < table.thresholds[index])
			++index;
		return index;
	};
	unsigned int current = zone(position);
	int64_t distance = int64_t(table.coarse[current]) * multiplier;
	int64_t next = int64_t(position) +
		(direction == FocusDirection::Increase ? distance : -distance);
	if (!signedPosition(next))
		return std::nullopt;
	unsigned int following = zone(static_cast<int32_t>(next));
	return FocusSteps{
		static_cast<int32_t>((int64_t(table.coarse[current]) + table.coarse[following]) / 2),
		static_cast<int32_t>((int64_t(table.fine[current]) + table.fine[following]) / 2),
	};
}

/* method0 is direct; method1 can split a longer move. Direct retains wait. */
inline std::optional<LensMove>
lensMove(int32_t position, FocusDirection direction, int32_t distance,
	 int32_t lower, int32_t upper, int32_t method,
	 int32_t splitStep, int32_t splitMargin, int32_t splitWait,
	 int32_t previousWait, bool forceDirect)
{
	if (!validDirection(direction) || method < 0 || method > 1 ||
	    lower > upper || position < lower || position > upper || distance < 0 ||
	    splitStep < 0 || splitMargin < 0 || splitWait < 0 || previousWait < 0)
		return std::nullopt;
	int64_t raw = int64_t(position) +
		(direction == FocusDirection::Increase ? int64_t(distance) : -int64_t(distance));
	if (!signedPosition(raw))
		return std::nullopt;
	int32_t target = std::clamp(static_cast<int32_t>(raw), lower, upper);
	int32_t next = target;
	int32_t wait = previousWait;
	if (method == 1 && !forceDirect) {
		int64_t delta = std::abs(int64_t(target) - position);
		if (delta > int64_t(splitStep) + splitMargin)
			delta = splitStep;
		int64_t candidate = int64_t(position) +
			(direction == FocusDirection::Increase ? delta : -delta);
		if (!signedPosition(candidate))
			return std::nullopt;
		next = static_cast<int32_t>(candidate);
		wait = splitWait;
	}
	bool moving = next != target;
	return LensMove{ next, moving ? target : 0, moving, wait };
}

/*
 * method2 reuses the prior method. Caller still owns frame acknowledgement,
 * search state and actual settled-image association. deferArrivalWait models
 * a recovered input flag whose complete state-machine meaning remains open.
 */
inline std::optional<DestinationMove>
destinationMove(int32_t position, int32_t destination, int32_t lower, int32_t upper,
		int32_t method, int32_t coarseStep, float fraction,
		int32_t smallThreshold, int32_t smallWait, int32_t largeWait,
		int32_t previousMethod, int32_t previousWait, bool deferArrivalWait)
{
	if (lower > upper || position < lower || position > upper ||
	    method < 0 || method > 2 || previousMethod < 0 || previousMethod > 1 ||
	    coarseStep <= 0 || !std::isfinite(fraction) || fraction <= 0.0f || fraction > 1.0f ||
	    smallThreshold < 0 || smallWait < 0 || largeWait < 0 || previousWait < 0)
		return std::nullopt;
	destination = std::clamp(destination, lower, upper);
	int64_t distance = std::abs(int64_t(destination) - position);
	if (distance > std::numeric_limits<int32_t>::max())
		return std::nullopt;
	int32_t selectedMethod = method == 2 ? previousMethod : method;
	int64_t movement = distance;
	if (selectedMethod == 0) {
		movement = std::min(distance, int64_t(coarseStep));
	} else if (distance > coarseStep) {
		/* Explicit single-precision product matches the original ARM64 code. */
		float scaled = fraction * static_cast<float>(distance);
		if (!std::isfinite(scaled) || double(scaled) > std::numeric_limits<int32_t>::max())
			return std::nullopt;
		movement = static_cast<int32_t>(scaled);
	}
	bool arrives = movement == distance;
	int32_t wait = previousWait;
	if (arrives && !deferArrivalWait)
		wait = movement ? (movement > smallThreshold ? largeWait : smallWait) : 0;
	int64_t next = int64_t(position) + (destination > position ? movement : -movement);
	if (!signedPosition(next))
		return std::nullopt;
	return DestinationMove{ static_cast<int32_t>(next), destination, selectedMethod, arrives, wait };
}

} /* namespace libcamera::caihong */

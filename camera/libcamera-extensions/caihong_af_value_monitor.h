/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace libcamera::caihong {

/*
 * Recovered generic OnePlus value monitor. A decision is an intermediate
 * result, not an instruction to move the lens. The owning autofocus state
 * machine still combines its scene, exposure and other monitor inputs.
 */
class FocusValueMonitor
{
public:
	struct Configuration {
		int32_t baseline;
		float threshold;
		int32_t consecutiveLimit;
		unsigned int samples;
		unsigned int polarity;
		bool warming;
		unsigned int graceFrames;
	};

	struct State {
		bool warming = false;
		int32_t seen = 0;
		int32_t consecutive = 0;
		float difference = 0;
		std::array<float, 10> history{};
		float value = 0;
		bool decision = false;
	};

	static std::optional<FocusValueMonitor> create(const Configuration &config)
	{
		if (config.baseline == std::numeric_limits<int32_t>::min() ||
		    !std::isfinite(config.threshold) || config.threshold < 0 ||
		    config.consecutiveLimit < 0 ||
		    config.consecutiveLimit == std::numeric_limits<int32_t>::max() ||
		    config.samples < 1 || config.samples > 10 ||
		    config.polarity > 1 || config.graceFrames > 255)
			return std::nullopt;
		return FocusValueMonitor(config);
	}

	std::optional<bool> update(float input)
	{
		if (!std::isfinite(input))
			return std::nullopt;
		for (unsigned int i = config_.samples - 1; i > 0; --i)
			state_.history[i] = state_.history[i - 1];
		state_.history[0] = input;
		std::array<float, 10> sorted = state_.history;
		std::sort(sorted.begin(), sorted.begin() + config_.samples);
		state_.value = sorted[config_.samples / 2];

		if (state_.warming) {
			int32_t before = state_.seen++;
			state_.decision = config_.polarity == 0;
			if (before >= static_cast<int32_t>(config_.graceFrames)) {
				state_.seen = 0;
				state_.consecutive = 0;
				state_.warming = false;
			}
			return state_.decision;
		}

		state_.difference = std::abs(std::abs(state_.value) -
			std::abs(static_cast<float>(config_.baseline)));
		bool condition = config_.polarity == 0 ?
			state_.difference < config_.threshold :
			state_.difference > config_.threshold;
		if (condition) {
			if (state_.consecutive <= config_.consecutiveLimit)
				++state_.consecutive;
		} else {
			state_.consecutive = 0;
		}
		state_.decision = config_.polarity == 0 ?
			state_.consecutive <= config_.consecutiveLimit :
			state_.consecutive > config_.consecutiveLimit;
		return state_.decision;
	}

	const State &state() const { return state_; }

	/* Resume after the owner's per-frame tuning update without clearing its
	 * median history, warm-up or consecutive counter. Reject states outside
	 * the finite, bounded domain qualified against the original library.
	 */
	static std::optional<FocusValueMonitor> resume(const Configuration &config,
	                                               const State &state)
	{
		auto monitor = create(config);
		if (!monitor || state.seen < 0 ||
		    state.seen == std::numeric_limits<int32_t>::max() ||
		    state.consecutive < 0 ||
		    state.consecutive == std::numeric_limits<int32_t>::max() ||
		    !std::isfinite(state.difference) || !std::isfinite(state.value))
			return std::nullopt;
		for (float value : state.history)
			if (!std::isfinite(value))
				return std::nullopt;
		monitor->state_ = state;
		return monitor;
	}

private:
	explicit FocusValueMonitor(const Configuration &config)
		: config_(config)
	{
		state_.warming = config.warming;
	}

	Configuration config_;
	State state_;
};

} /* namespace libcamera::caihong */

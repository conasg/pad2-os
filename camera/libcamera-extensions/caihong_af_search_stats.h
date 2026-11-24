/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace libcamera::caihong {

/*
 * HCUpdateFv's bounded history and evaluation wait, plus HCProcess's accepted
 * sample count. This consumes already-associated logical lens position/FoM.
 * It neither establishes physical settling nor chooses a new lens position.
 */
class FocusSearchStats
{
public:

	static constexpr unsigned int capacity = 100;
	enum class Result { Waiting, Accepted, Exhausted, Invalid };
	enum class Trend : int32_t { First = 0, Increasing = 1, Decreasing = 2, Uncertain = 3 };
	struct Configuration {
		float increasingRatio;
		float decreasingRatio;
		int32_t lowPosition;
		float suppressedDropRatio;
	};
	struct Sample {
		int32_t position = 0;
		float value = 0;
		float ratio = 0;
		Trend trend = Trend::First;
	};
	struct State {
		unsigned int count = 0;
		unsigned int wait = 0;
		std::array<Sample, capacity> samples{};
		float maximum = 0;
		float minimum = std::numeric_limits<float>::max();
		std::array<int32_t, 3> peaks{ -1, -1, -1 };
		int32_t minimumIndex = -1;
		unsigned int decreasingCount = 0;
		unsigned int lowPositionCount = 0;
		unsigned int lastIncreasingIndex = 0;
	};

	static std::optional<FocusSearchStats> create(const Configuration &config)
	{
		if (!std::isfinite(config.increasingRatio) || config.increasingRatio < 1.0f ||
		    !std::isfinite(config.decreasingRatio) || config.decreasingRatio <= 0.0f || config.decreasingRatio > 1.0f ||
		    !std::isfinite(config.suppressedDropRatio) || config.suppressedDropRatio <= 0.0f || config.suppressedDropRatio > 1.0f)
			return std::nullopt;
		return FocusSearchStats(config);
	}

	void reset() { state_ = {}; }
	bool wait(unsigned int evaluations)
	{
		if (evaluations > capacity)
			return false;
		state_.wait = evaluations;
		return true;
	}

	Result update(int32_t position, float value, bool suppressDrop)
	{
		if (!std::isfinite(value) || value < 0)
			return Result::Invalid;
		if (state_.wait) {
			--state_.wait;
			return Result::Waiting;
		}
		if (state_.count == capacity)
			return Result::Exhausted;
		if (!value)
			value = 0.001f;

		unsigned int index = state_.count;
		Sample sample{ position, value, -1.0f, Trend::First };
		if (index) {
			float previous = state_.samples[index - 1].value;
			sample.ratio = value / previous;
			if (!std::isfinite(sample.ratio))
				return Result::Invalid;
			if (suppressDrop && sample.ratio < config_.suppressedDropRatio) {
				sample.value = previous;
				sample.ratio = 1.0f;
			}
			if (sample.ratio >= config_.increasingRatio) {
				sample.trend = Trend::Increasing;
				state_.lastIncreasingIndex = index;
				state_.decreasingCount = 0;
			} else if (sample.ratio > config_.decreasingRatio) {
				sample.trend = Trend::Uncertain;
			} else {
				sample.trend = Trend::Decreasing;
				++state_.decreasingCount;
			}
			if (sample.ratio <= 1.0f && position <= config_.lowPosition)
				++state_.lowPositionCount;
		}
		state_.samples[index] = sample;

		/* Keep native tie handling and its treatment of absent 2nd/3rd peaks. */
		if (state_.maximum <= sample.value) {
			state_.maximum = sample.value;
			state_.peaks[2] = state_.peaks[1];
			state_.peaks[1] = state_.peaks[0];
			state_.peaks[0] = index;
		} else if (state_.peaks[1] != -1 && state_.samples[state_.peaks[1]].value <= sample.value) {
			state_.peaks[2] = state_.peaks[1];
			state_.peaks[1] = index;
		} else if (state_.peaks[2] != -1 && state_.samples[state_.peaks[2]].value <= sample.value) {
			state_.peaks[2] = index;
		}
		if (state_.minimum >= sample.value) {
			state_.minimum = sample.value;
			state_.minimumIndex = index;
		}
		++state_.count;
		return Result::Accepted;
	}

	const State &state() const { return state_; }

private:
	explicit FocusSearchStats(const Configuration &config) : config_(config) {}
	Configuration config_;
	State state_;
};

} /* namespace libcamera::caihong */

/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once

#include "caihong_af_motion.h"
#include "caihong_af_search_stats.h"

namespace libcamera::caihong {

/*
 * Linux contrast-search adapter for the processed NV12 metric. Reuses the
 * recovered OEM step schedule/history, but does not claim to reproduce the
 * Android HAF/PDAF/scene state machine or its native BF statistics. No hardware
 * access: the caller executes bounded trajectories and supplies settled samples.
 */
class CalibratedContrastSearch
{
public:
	struct Configuration {
		FocusStepTable steps;
		unsigned int positions;
		float coarseDropRatio;
		float minimumProminence;
		float verificationRatio;
		std::optional<FocusStepTable> broadSteps = std::nullopt;
	};
	enum class Stage { Baseline, Coarse, Fine, Returning, Finished, Failed, Cancelled };
	struct State {
		Stage stage = Stage::Cancelled;
		unsigned int target = 0;
		unsigned int accepted = 0;
		bool focused = false;
	};

	static std::optional<CalibratedContrastSearch> create(const Configuration &config)
	{
		if (config.positions < 2 || config.positions > 4096 ||
		    !std::isfinite(config.coarseDropRatio) || config.coarseDropRatio <= 0 || config.coarseDropRatio >= 1 ||
		    !std::isfinite(config.minimumProminence) || config.minimumProminence <= 0 || config.minimumProminence >= 1 ||
		    !std::isfinite(config.verificationRatio) || config.verificationRatio <= 0 || config.verificationRatio > 1 ||
		    !focusSteps(0, FocusDirection::Increase, 1, config.steps))
			return std::nullopt;
		for (unsigned int i = 0; i < config.steps.coarse.size(); ++i) {
			if (config.steps.coarse[i] > static_cast<int32_t>(config.positions) ||
			    config.steps.fine[i] > static_cast<int32_t>(config.positions))
				return std::nullopt;
		}
		if (config.broadSteps) {
			auto alternate = config;
			alternate.steps = *config.broadSteps;
			alternate.broadSteps.reset();
			if (!create(alternate))
				return std::nullopt;
		}
		return CalibratedContrastSearch(config);
	}

	bool start(unsigned int current, bool coverRange = false)
	{
		if (current >= config_.positions)
			return false;
		state_ = { Stage::Baseline, current, 0, false };
		initial_ = best_ = visitedMin_ = visitedMax_ = current;
		bestValue_ = 0;
		minimumValue_ = std::numeric_limits<float>::max();
		reversed_ = false;
		validPeak_ = false;
		broad_ = coverRange;
		direction_ = FocusDirection::Increase;
		drops_ = 0;
		stats_.reset();
		return true;
	}

	void cancel() { state_.stage = Stage::Cancelled; state_.focused = false; }

	bool sample(unsigned int position, float value)
	{
		if (state_.stage == Stage::Finished || state_.stage == Stage::Failed ||
		    state_.stage == Stage::Cancelled || position != state_.target ||
		    !std::isfinite(value) || value < 0)
			return false;
		if (stats_.update(position, value, false) != FocusSearchStats::Result::Accepted) {
			state_.stage = Stage::Failed;
			return false;
		}
		++state_.accepted;
		if (state_.stage == Stage::Returning) {
			state_.focused = validPeak_ && value >= bestValue_ * config_.verificationRatio;
			state_.stage = Stage::Finished;
			return true;
		}
		minimumValue_ = std::min(minimumValue_, value);
		if (value > bestValue_) {
			bestValue_ = value;
			best_ = position;
		}
		visitedMin_ = std::min(visitedMin_, position);
		visitedMax_ = std::max(visitedMax_, position);

		if (state_.stage == Stage::Baseline) {
			state_.stage = Stage::Coarse;
			if (broad_) {
				unsigned int endpoint = currentEndpoint();
				direction_ = endpoint ? FocusDirection::Decrease : FocusDirection::Increase;
				if (position != endpoint)
					state_.target = endpoint;
				else
					step(position, false);
				return true;
			}
			if (!step(position, false))
				reverse(position);
			return true;
		}
		if (state_.stage == Stage::Fine) {
			if (position >= fineEnd_) {
				finishSearch();
			} else {
				auto steps = focusSteps(position, FocusDirection::Increase, 1, activeSteps());
				state_.target = std::min(fineEnd_, position + static_cast<unsigned int>(steps->fine));
			}
			return true;
		}
		if (broad_) {
			bool atEnd = direction_ == FocusDirection::Increase ? position + 1 == config_.positions : position == 0;
			if (atEnd)
				beginFine();
			else
				step(position, false);
			return true;
		}

		if (value < bestValue_ * config_.coarseDropRatio)
			++drops_;
		else
			drops_ = 0;
		bool atEnd = direction_ == FocusDirection::Increase ? position + 1 == config_.positions : position == 0;
		bool prominent = bestValue_ > 0 && minimumValue_ <= bestValue_ * (1.0f - config_.minimumProminence);
		if (drops_ >= 2 || atEnd) {
			if (!reversed_ && best_ == initial_) {
				reverse(initial_);
			} else if (prominent) {
				beginFine();
			} else if (visitedMin_ || visitedMax_ + 1 < config_.positions) {
				reverse(initial_);
			} else {
				validPeak_ = false;
				state_.target = initial_;
				state_.stage = Stage::Returning;
			}
		} else {
			step(position, false);
		}
		return true;
	}

	const State &state() const { return state_; }
	const FocusSearchStats::State &history() const { return stats_.state(); }

private:
	unsigned int currentEndpoint() const { return initial_ < config_.positions / 2 ? 0 : config_.positions - 1; }
	const FocusStepTable &activeSteps() const { return broad_ && config_.broadSteps ? *config_.broadSteps : config_.steps; }
	explicit CalibratedContrastSearch(const Configuration &config)
		: config_(config), stats_(*FocusSearchStats::create({ 1.005f, 0.995f, 136, 0.995f }))
	{
	}

	bool step(unsigned int from, bool fine)
	{
		auto steps = focusSteps(from, direction_, 1, activeSteps());
		unsigned int distance = fine ? steps->fine : steps->coarse;
		unsigned int target = direction_ == FocusDirection::Increase ?
			std::min(config_.positions - 1, from + distance) : from - std::min(from, distance);
		state_.target = target;
		return target != from;
	}
	void reverse(unsigned int from)
	{
		reversed_ = true;
		drops_ = 0;
		direction_ = direction_ == FocusDirection::Increase ? FocusDirection::Decrease : FocusDirection::Increase;
		if (!step(from, false)) {
			if (bestValue_ > 0)
				beginFine();
			else {
				state_.stage = Stage::Failed;
				state_.focused = false;
			}
		}
	}
	void beginFine()
	{
		auto steps = focusSteps(best_, FocusDirection::Increase, 1, activeSteps());
		unsigned int radius = steps->coarse;
		fineEnd_ = std::min(config_.positions - 1, best_ + radius);
		state_.target = best_ - std::min(best_, radius);
		state_.stage = Stage::Fine;
	}
	void finishSearch()
	{
		validPeak_ = bestValue_ > 0 && minimumValue_ <= bestValue_ * (1.0f - config_.minimumProminence);
		state_.target = validPeak_ ? best_ : initial_;
		state_.stage = Stage::Returning;
	}

	Configuration config_;
	FocusSearchStats stats_;
	State state_;
	unsigned int initial_ = 0, best_ = 0, visitedMin_ = 0, visitedMax_ = 0, fineEnd_ = 0, drops_ = 0;
	FocusDirection direction_ = FocusDirection::Increase;
	float bestValue_ = 0, minimumValue_ = 0;
	bool reversed_ = false, validPeak_ = false;
	bool broad_ = false;
};

} /* namespace libcamera::caihong */

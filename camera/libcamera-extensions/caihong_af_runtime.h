/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once

#include "caihong_af_contrast_search.h"
#include "caihong_af_frame_gate.h"
#include "caihong_af_scene_monitor.h"
#include "caihong_af_trajectory.h"

namespace libcamera::caihong {

/* Single capture-thread controller. Lens writes remain explicit caller actions. */
class FocusRuntime
{
public:
	enum class Mode { Manual, Auto, Continuous };
	enum class Status { Idle, Scanning, Focused, Failed };
	struct Configuration {
		FocusLensMap lens;
		CalibratedContrastSearch::Configuration search;
		FocusSceneMonitor::Configuration monitor;
		unsigned int maxDacStep;
		uint64_t writeIntervalNs;
		uint64_t sampleGuardNs;
		uint64_t searchTimeoutNs;
		float comparisonExposureChange = .20f;
	};
	struct Write {
		uint64_t generation;
		unsigned int logical;
		int32_t dac;
	};

	static std::optional<FocusRuntime> create(const Configuration &config)
	{
		auto search = CalibratedContrastSearch::create(config.search);
		auto monitor = FocusSceneMonitor::create(config.monitor);
		if (!search || !monitor || config.lens.positions().size() != config.search.positions ||
		    !config.maxDacStep || config.maxDacStep > 1023 ||
		    !config.writeIntervalNs || config.writeIntervalNs > 1000000000ULL ||
		    !config.sampleGuardNs || config.sampleGuardNs > 1000000000ULL ||
		    config.searchTimeoutNs < 1000000000ULL || config.searchTimeoutNs > 60000000000ULL ||
		    !std::isfinite(config.comparisonExposureChange) || config.comparisonExposureChange < config.monitor.exposureChange ||
		    config.comparisonExposureChange > 1)
			return std::nullopt;
		return FocusRuntime(config, *search, *monitor);
	}

	bool beginCapture(uint64_t session, int32_t commandedDac, uint64_t now)
	{
		cancel();
		if (!gate_.beginCapture(session) || !setKnownPosition(commandedDac) || !now)
			return false;
		mode_ = Mode::Manual;
		lastWrite_ = now;
		return true;
	}

	bool setMode(Mode mode, uint64_t now)
	{
		cancel();
		mode_ = mode;
		return mode != Mode::Continuous || trigger(now, true);
	}

	bool trigger(uint64_t now, bool coverRange = false)
	{
		if (mode_ == Mode::Manual || !known_ || !now || !nextGeneration())
			return false;
		plan_.clear();
		cursor_ = 0;
		inFlight_.reset();
		monitor_.cancel();
		rebased_ = false;
		sampleCount_ = 0;
		metricCommand_ = 0;
		searchStarted_ = now;
		restartPending_ = false;
		comparisonExposure_ = 0;
		broadSearch_ = coverRange;
		broadRestartPending_ = false;
		searchSignature_.reset();
		stableControls_ = 0;
		status_ = Status::Scanning;
		if (!search_.start(logical_, coverRange) || !gate_.arm(dac_, now, config_.sampleGuardNs, 0)) {
			fail();
			return false;
		}
		return true;
	}

	void cancel()
	{
		nextGeneration();
		search_.cancel();
		monitor_.cancel();
		gate_.cancel();
		plan_.clear();
		cursor_ = sampleCount_ = 0;
		inFlight_.reset();
		metricCommand_ = 0;
		rebased_ = false;
		status_ = Status::Idle;
		previousExposure_ = previousLuma_ = 0;
		comparisonExposure_ = 0;
		restartPending_ = broadSearch_ = broadRestartPending_ = false;
		stableControls_ = 0;
		searchSignature_.reset();
	}

	/* Call only after a successful explicit manual write; it never restarts CAF. */
	bool manualWritten(int32_t dac, uint64_t completedNs)
	{
		if (mode_ != Mode::Manual || !completedNs)
			return false;
		cancel();
		lastWrite_ = completedNs;
		return setKnownPosition(dac);
	}

	std::optional<Write> writeDue(uint64_t now)
	{
		if (status_ == Status::Scanning && now >= searchStarted_ &&
		    now - searchStarted_ >= config_.searchTimeoutNs) {
			bool uncertainWrite = bool(inFlight_);
			bool retryBroad = broadSearch_;
			fail();
			if (!uncertainWrite && known_) {
				broadSearch_ = retryBroad;
				gate_.arm(dac_, now, config_.sampleGuardNs, 0);
			}
			return std::nullopt;
		}
		if (mode_ == Mode::Manual || status_ != Status::Scanning || inFlight_ ||
		    cursor_ == plan_.size() || now < lastWrite_ || now - lastWrite_ < config_.writeIntervalNs)
			return std::nullopt;
		const auto &point = plan_[cursor_];
		inFlight_ = Write{ generation_, point.logical, point.dac };
		return inFlight_;
	}

	std::optional<uint64_t> nextWriteTime() const
	{
		if (mode_ == Mode::Manual || status_ != Status::Scanning || inFlight_ || cursor_ == plan_.size() ||
		    config_.writeIntervalNs > std::numeric_limits<uint64_t>::max() - lastWrite_)
			return std::nullopt;
		return lastWrite_ + config_.writeIntervalNs;
	}

	bool written(const Write &write, bool success, uint64_t completedNs)
	{
		if (!inFlight_ || write.generation != generation_ ||
		    write.generation != inFlight_->generation || write.logical != inFlight_->logical || write.dac != inFlight_->dac)
			return false;
		inFlight_.reset();
		if (!success || !completedNs || completedNs < lastWrite_) {
			fail();
			return false;
		}
		logical_ = write.logical;
		dac_ = write.dac;
		lastWrite_ = completedNs;
		++cursor_;
		if (cursor_ == plan_.size() && !gate_.arm(dac_, completedNs, config_.sampleGuardNs, 0)) {
			fail();
			return false;
		}
		return true;
	}

	std::optional<uint64_t> acceptsFrame(uint64_t session, uint64_t sequence, uint64_t sourceNs,
					 uint64_t frameDurationNs = 0)
	{
		if (mode_ == Mode::Manual || inFlight_ || cursor_ != plan_.size())
			return std::nullopt;
		if (frameDurationNs > std::numeric_limits<uint64_t>::max() / 3)
			return std::nullopt;
		uint64_t delay = std::max(config_.sampleGuardNs, 3 * frameDurationNs);
		if (sourceNs < lastWrite_ || sourceNs - lastWrite_ < delay)
			return std::nullopt;
		auto a = gate_.observe(session, sequence, sourceNs);
		if (a.result != FocusFrameGate::Result::Ready)
			return std::nullopt;
		if (ticket_ == std::numeric_limits<uint64_t>::max()) {
			fail();
			return std::nullopt;
		}
		metricCommand_ = ++ticket_;
		return metricCommand_;
	}

	bool metric(uint64_t command, float contrast, float exposure, float luma, uint64_t now,
		    const FocusSceneSignature *signature = nullptr)
	{
		if (!command || command != metricCommand_ || mode_ == Mode::Manual ||
		    !std::isfinite(contrast) || contrast < 0 || !std::isfinite(exposure) || exposure <= 0 ||
		    !std::isfinite(luma) || luma <= 0 || !now || (signature && !signature->valid()))
			return false;
		metricCommand_ = 0;
		if (status_ != Status::Scanning) {
			if (mode_ == Mode::Continuous) {
				if (!rebased_ && contrast > 0)
					return trigger(now, broadSearch_);
				if (monitor_.update(contrast, exposure, luma, signature) == FocusSceneMonitor::Result::Refocus)
					return trigger(now, monitor_.appearanceTriggered());
			}
			return true;
		}
		if (signature) {
			if (!searchSignature_)
				searchSignature_ = *signature;
			else if (!restartPending_) {
				auto distance = searchSignature_->difference(*signature);
				if (distance && *distance > config_.monitor.appearanceChange) {
					restartPending_ = true;
					broadRestartPending_ = true;
					stableControls_ = 0;
					sampleCount_ = 0;
				}
			}
		}
		bool exposureJump = previousExposure_ > 0 && std::abs(exposure / previousExposure_ - 1.0f) > config_.monitor.exposureChange;
		bool lumaJump = previousLuma_ > 0 && std::abs(luma / previousLuma_ - 1.0f) > config_.monitor.lumaChange;
		if (exposureJump || lumaJump) {
			/* Small exposure updates invalidate the current median, not every
			 * earlier normalized-contrast comparison. Large cumulative changes
			 * below are measured from a stable episode anchor, not framewise.
			 * Preserve the existing conservative luma/scene restart policy.
			 */
			restartPending_ |= lumaJump;
			stableControls_ = 0;
			sampleCount_ = 0;
		}
		previousExposure_ = exposure;
		previousLuma_ = luma;
		if (stableControls_ < config_.monitor.stableFrames) {
			++stableControls_;
			return true;
		}
		if (!comparisonExposure_)
			comparisonExposure_ = exposure;
		else if (std::abs(exposure / comparisonExposure_ - 1.0f) > config_.comparisonExposureChange)
			restartPending_ = true;
		if (restartPending_) {
			uint64_t deadlineStart = searchStarted_;
			bool restarted = trigger(now, broadSearch_ || broadRestartPending_);
			searchStarted_ = deadlineStart;
			return restarted;
		}
		samples_[sampleCount_++] = contrast;
		if (sampleCount_ < samples_.size())
			return true;
		sampleCount_ = 0;
		auto sorted = samples_;
		std::sort(sorted.begin(), sorted.end());
		float value = sorted[1];
		if (!search_.sample(logical_, value)) {
			fail();
			return false;
		}
		const auto &state = search_.state();
		if (state.stage == CalibratedContrastSearch::Stage::Finished) {
			status_ = state.focused ? Status::Focused : Status::Failed;
			rebased_ = monitor_.rebase(value, exposure, luma, signature);
			return true;
		}
		if (state.stage == CalibratedContrastSearch::Stage::Failed) {
			fail();
			return false;
		}
		return target(state.target, now);
	}

	Status status() const { return status_; }
	Mode mode() const { return mode_; }
	int32_t commandedDac() const { return dac_; }
	unsigned int logicalPosition() const { return logical_; }
	const CalibratedContrastSearch::State &searchState() const { return search_.state(); }
	uint64_t searchGeneration() const { return generation_; }
	bool broadSearch() const { return broadSearch_; }
	float comparisonExposure() const { return comparisonExposure_; }
	std::optional<float> appearanceDifference(const FocusSceneSignature &signature) const
	{
		if (status_ != Status::Scanning)
			return monitor_.appearanceDifference(signature);
		return searchSignature_ ? searchSignature_->difference(signature) : std::nullopt;
	}

private:
	FocusRuntime(const Configuration &config, const CalibratedContrastSearch &search,
		     const FocusSceneMonitor &monitor) : config_(config), search_(search), monitor_(monitor) {}
	bool setKnownPosition(int32_t dac)
	{
		const auto &positions = config_.lens.positions();
		auto it = std::find(positions.begin(), positions.end(), dac);
		known_ = it != positions.end();
		if (known_) {
			dac_ = dac;
			logical_ = std::distance(positions.begin(), it);
		}
		return known_;
	}
	bool nextGeneration()
	{
		if (generation_ == std::numeric_limits<uint64_t>::max()) {
			known_ = false;
			return false;
		}
		++generation_;
		return true;
	}
	bool target(unsigned int logical, uint64_t now)
	{
		auto plan = focusTrajectory(config_.lens, config_.search.steps, logical_, logical, config_.maxDacStep);
		if (!plan) { fail(); return false; }
		plan_ = std::move(*plan);
		cursor_ = 0;
		gate_.cancel();
		metricCommand_ = 0;
		if (plan_.empty()) {
			logical_ = logical;
			if (!gate_.arm(dac_, now, config_.sampleGuardNs, 0)) { fail(); return false; }
		}
		return true;
	}
	void fail()
	{
		cancel();
		status_ = Status::Failed;
	}
	Configuration config_;
	CalibratedContrastSearch search_;
	FocusSceneMonitor monitor_;
	FocusFrameGate gate_;
	Mode mode_ = Mode::Manual;
	Status status_ = Status::Idle;
	std::vector<FocusWaypoint> plan_;
	size_t cursor_ = 0, sampleCount_ = 0;
	std::array<float, 3> samples_{};
	std::optional<Write> inFlight_;
	std::optional<FocusSceneSignature> searchSignature_;
	uint64_t generation_ = 0, lastWrite_ = 0, metricCommand_ = 0, ticket_ = 0, searchStarted_ = 0;
	unsigned int logical_ = 0;
	int32_t dac_ = 0;
	bool known_ = false, rebased_ = false;
	bool restartPending_ = false;
	bool broadSearch_ = false, broadRestartPending_ = false;
	unsigned int stableControls_ = 0;
	float previousExposure_ = 0, previousLuma_ = 0;
	float comparisonExposure_ = 0;
};

} /* namespace libcamera::caihong */

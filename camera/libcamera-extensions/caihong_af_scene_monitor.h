/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once

#include "caihong_af_value_monitor.h"
#include "caihong_af_scene_signature.h"

namespace libcamera::caihong {

/*
 * Linux refocus adapter for normalized contrast. The recovered value monitor
 * supplies filtering/hysteresis; these relative contrast/photometric guards
 * are Linux policy, not a reconstruction of Android's SAD/gyro/PDAF inputs.
 * Feed only unique, correctly-associated source frames.
 */
class FocusSceneMonitor
{
public:
	struct Configuration {
		float contrastChange;
		float exposureChange;
		float lumaChange;
		unsigned int stableFrames;
		unsigned int cooldownFrames;
		float appearanceChange = .10f;
	};
	enum class Result { Unarmed, Unstable, Quiet, Refocus, Invalid };

	static std::optional<FocusSceneMonitor> create(const Configuration &config)
	{
		if (!std::isfinite(config.contrastChange) || config.contrastChange <= 0 || config.contrastChange > 1 ||
		    !std::isfinite(config.exposureChange) || config.exposureChange <= 0 || config.exposureChange > 1 ||
		    !std::isfinite(config.lumaChange) || config.lumaChange <= 0 || config.lumaChange > 1 ||
		    !config.stableFrames || config.stableFrames > 100 || config.cooldownFrames > 300 ||
		    !std::isfinite(config.appearanceChange) || config.appearanceChange <= 0 || config.appearanceChange > 1)
			return std::nullopt;
		return FocusSceneMonitor(config);
	}

	bool rebase(float contrast, float exposure, float luma, const FocusSceneSignature *signature = nullptr)
	{
		if (!valid(contrast) || !valid(exposure) || !valid(luma) || (signature && !signature->valid()))
			return false;
		reference_ = contrast;
		previousExposure_ = exposure;
		previousLuma_ = luma;
		stable_ = 0;
		cooldown_ = config_.cooldownFrames;
		latched_ = false;
		appearanceTriggered_ = false;
		referenceSignature_ = signature ? std::optional<FocusSceneSignature>(*signature) : std::nullopt;
		appearanceFrames_ = 0;
		resetFilter();
		return true;
	}

	void cancel() { reference_ = 0; monitor_.reset(); referenceSignature_.reset(); appearanceFrames_ = 0; appearanceTriggered_ = false; }
	std::optional<float> appearanceDifference(const FocusSceneSignature &signature) const
	{
		return referenceSignature_ ? referenceSignature_->difference(signature) : std::nullopt;
	}
	bool appearanceTriggered() const { return appearanceTriggered_; }

	Result update(float contrast, float exposure, float luma, const FocusSceneSignature *signature = nullptr)
	{
		if (!reference_ || !monitor_)
			return Result::Unarmed;
		if (!valid(contrast) || !valid(exposure) || !valid(luma) || (signature && !signature->valid()))
			return Result::Invalid;
		if (cooldown_)
			--cooldown_;
		bool changed = std::abs(exposure / previousExposure_ - 1.0f) > config_.exposureChange ||
			       std::abs(luma / previousLuma_ - 1.0f) > config_.lumaChange;
		previousExposure_ = exposure;
		previousLuma_ = luma;
		if (changed) {
			stable_ = 0;
			appearanceFrames_ = 0;
			resetFilter();
			return Result::Unstable;
		}
		if (stable_ < config_.stableFrames) {
			++stable_;
			return Result::Unstable;
		}
		if (signature && referenceSignature_) {
			auto distance = referenceSignature_->difference(*signature);
			if (distance && *distance > config_.appearanceChange)
				appearanceFrames_ = std::min(appearanceFrames_ + 1, config_.stableFrames);
			else
				appearanceFrames_ = 0;
		}
		bool appearanceChanged = signature && referenceSignature_ && appearanceFrames_ >= config_.stableFrames;
		float normalized = (contrast / reference_) * 65536.0f;
		auto result = monitor_->update(normalized);
		if (!result)
			return Result::Invalid;
		if ((*result || appearanceChanged) && !cooldown_ && !latched_) {
			latched_ = true;
			appearanceTriggered_ = appearanceChanged;
			return Result::Refocus;
		}
		return Result::Quiet;
	}

private:
	explicit FocusSceneMonitor(const Configuration &config) : config_(config) {}
	static bool valid(float value) { return std::isfinite(value) && value > 0; }
	void resetFilter()
	{
		monitor_ = FocusValueMonitor::create({ 65536, config_.contrastChange * 65536.0f,
						    2, 5, 1, true, 4 });
	}
	Configuration config_;
	std::optional<FocusValueMonitor> monitor_;
	std::optional<FocusSceneSignature> referenceSignature_;
	float reference_ = 0, previousExposure_ = 0, previousLuma_ = 0;
	unsigned int stable_ = 0, cooldown_ = 0;
	unsigned int appearanceFrames_ = 0;
	bool latched_ = false;
	bool appearanceTriggered_ = false;
};

} /* namespace libcamera::caihong */

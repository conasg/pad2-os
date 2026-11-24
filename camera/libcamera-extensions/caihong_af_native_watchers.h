/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_monitor.h"
#include "caihong_af_value_monitor.h"

namespace libcamera::caihong {

/* Original AEC (+0xbefa4) and motion (+0xbd08c) watcher orchestration, including
 * per-frame tuning refresh. No new scene-change thresholds or lens policy.
 * The configured baseline and the active baseline are separate native fields;
 * SetTuning updates the former without rebasing/resetting the running filter.
 */
struct NativeFocusWatchers {
	struct Configuration {
		float threshold;
		int32_t consecutiveLimit;
		uint8_t graceFrames;
		uint32_t polarity;
		int32_t configuredBaseline;
		uint32_t samples;
	};
	struct Filter {
		int32_t activeBaseline;
		FocusValueMonitor::State state;
		Configuration config;
	};
	struct Aec {
		float sad, sadr;
		NativeFocusMonitor::Channel result;
		Filter stable, change;
	};
	struct Motion {
		Filter stable, change;
		uint32_t enabled;
		std::array<float, 3> velocity;
		float statistic;
		NativeFocusMonitor::Channel result;
	};
	static Aec initializeAec(Configuration stable, Configuration change)
	{
		Aec state{};
		state.result = { 0, 0, 1, 1 };
		state.stable.state.warming = true;
		state.change.state.warming = true;
		state.stable.config = stable;
		state.change.config = change;
		return state;
	}
	static Motion initializeMotion(Configuration stable, Configuration change)
	{
		Motion state{};
		state.stable.state.warming = true;
		state.change.state.warming = true;
		state.stable.config = stable;
		state.change.config = change;
		return state;
	}
	/* Original +0xc0444: preserve tuning, difference, last value and the
	 * unused tail of the history. The outer HAF supplies the rebase event.
	 */
	static bool rearm(Filter &filter)
	{
		if (filter.config.samples < 1 || filter.config.samples > 10)
			return false;
		filter.activeBaseline = 0;
		filter.state.warming = true;
		filter.state.seen = 0;
		filter.state.consecutive = 0;
		filter.state.decision = false;
		std::fill_n(filter.state.history.begin(), filter.config.samples, 0.0f);
		return true;
	}
	static std::optional<bool> update(Filter &filter, float input)
	{
		const auto &c = filter.config;
		auto monitor = FocusValueMonitor::resume({ filter.activeBaseline,
			c.threshold, c.consecutiveLimit, c.samples, c.polarity,
			filter.state.warming, c.graceFrames }, filter.state);
		if (!monitor)
			return std::nullopt;
		auto result = monitor->update(input);
		if (result)
			filter.state = monitor->state();
		return result;
	}
	static bool aec(Aec &state, float sad, float sadr,
	                Configuration stable, Configuration change,
	                bool suppressTrigger)
	{
		Aec next = state;
		next.sad = sad;
		next.sadr = sadr;
		next.stable.config = stable;
		next.change.config = change;
		auto changed = update(next.change, sadr);
		auto unstable = update(next.stable, sad);
		if (!changed || !unstable)
			return false;
		uint32_t trigger = *changed && !suppressTrigger;
		next.result = { trigger, trigger, uint32_t(!*unstable), 1 };
		state = next;
		return true;
	}
	static bool motion(Motion &state, uint32_t enabled,
	                   std::array<float, 3> velocity, float statistic,
	                   Configuration stable, Configuration change)
	{
		Motion next = state;
		next.enabled = enabled;
		next.velocity = velocity;
		next.statistic = statistic;
		next.stable.config = stable;
		next.change.config = change;
		next.result = { 0, 0, 1, 0 };
		if (enabled) {
			auto changed = update(next.change, statistic);
			auto unstable = update(next.stable, statistic);
			if (!changed || !unstable)
				return false;
			next.result = { uint32_t(*changed), uint32_t(*changed),
				uint32_t(!*unstable), 1 };
		}
		state = next;
		return true;
	}
};
} // namespace libcamera::caihong

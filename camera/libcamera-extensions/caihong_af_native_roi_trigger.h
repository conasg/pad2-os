/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cstdint>

namespace libcamera::caihong {

/* Original HAF ROI-change reset/trigger gate +0x566f4. Upstream ROI selection
 * and backend reset/trigger implementations remain separate dependencies.
 * ROI type numbers are retained without guessing application-level semantics.
 */
struct NativeFocusRoiTrigger {
	enum class Action { ResetMonitor, ResetSearch, RebaseAecData, Trigger };
	struct Input {
		uint32_t type, previousType;
		std::array<uint32_t, 4> rectangle, previousRectangle;
	};
	template<class Backend>
	static bool process(const Input &in, uint32_t &field164, Backend &backend)
	{
		if (in.type != 2 && in.previousType != 2)
			return true;
		if (in.type == in.previousType && in.rectangle == in.previousRectangle)
			return true;
		if (!backend.invoke(Action::ResetMonitor) ||
		    !backend.invoke(Action::ResetSearch) ||
		    !backend.invoke(Action::RebaseAecData))
			return false;
		field164 = 0;
		if ((in.type & ~1u) == 2 && !backend.invoke(Action::Trigger))
			return false;
		return true;
	}
};
} // namespace libcamera::caihong

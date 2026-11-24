/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <cstdint>

namespace libcamera::caihong {

/* Original HAF PostProcess +0x57db0 / FocusStatusManager +0x57518.
 * The search/preprocess stages still supply status and the rebase request;
 * this component does not decide when a new focus search is needed.
 * Offset names deliberately retain fields whose upstream meaning is unproven.
 */
struct NativeFocusPostProcess {
	enum class Action { RebaseAecData, RearmAecChange, RearmDepth };
	struct State {
		uint32_t status;             // context+13428
		uint32_t field68;
		uint32_t flag2716;
		uint32_t publicStatus;       // context+88
		uint32_t rebaseRequested;    // context+204
		uint32_t field232, field276, field16, haf5908;
	};
	template<class Backend>
	static bool process(State &s, Backend &backend)
	{
		if (s.status == 4 && !s.field68)
			s.flag2716 = 1;
		switch (s.status) {
		case 0: s.publicStatus = 0; break;
		case 1: case 4: s.publicStatus = 2; break;
		case 2: case 3: s.publicStatus = 1; break;
		default: break;
		}
		if (s.rebaseRequested) {
			s.rebaseRequested = 0;
			if (!backend.invoke(Action::RebaseAecData) ||
			    !backend.invoke(Action::RearmAecChange))
				return false;
		}
		if (s.status == 4 && !backend.invoke(Action::RearmDepth))
			return false;
		s.field232 = s.field276 = s.haf5908 = s.field16 = 0;
		return true;
	}
};
} // namespace libcamera::caihong

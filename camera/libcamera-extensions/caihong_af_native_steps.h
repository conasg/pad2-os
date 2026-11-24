/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_motion.h"
namespace libcamera::caihong {
/* Original HCCalMoveStep +0x9b118 selects both current/following-zone tables
 * from HC alternate1928. Tables are decoded inputs, not independently tuned.
 * Retain the previously qualified primitive's checked arithmetic/domain.
 */
struct NativeFocusSteps {
	struct Configuration { FocusStepTable ordinary, alternate; };
	static std::optional<FocusSteps> calculate(int32_t position, FocusDirection direction,
	                                          int32_t multiplier, bool alternate,
	                                          const Configuration &c)
	{
		return focusSteps(position, direction, multiplier, alternate ? c.alternate : c.ordinary);
	}
};
} // namespace libcamera::caihong

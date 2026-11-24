/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_caf_input.h"
#include "caihong_af_native_caf_history.h"
namespace libcamera::caihong {
struct NativeCafLifecycle {
	struct State {
		NativeCafInput::State input;
		NativeCafHistory::State history;
		uint32_t status,initialized,request;
		uint64_t restart;
		uint8_t skip;
	};
	/* Native47F90 clears only the PDAF history, not the search history or its
	 * missing-sample byte. Previous search target lies outside the cleared input.
	 */
	static void reset(State &s)
	{
		int32_t previous=s.input.previousTarget;
		s.input={};s.input.previousTarget=previous;s.input.firstRun=1;
		s.status=s.initialized=s.request=0;s.restart=0;s.skip=0;s.history.pdaf.clear();
	}
	/* Native4ABDC and its status setter4A9E4, with all child inputs recovered. */
	static void publish(uint32_t stage,uint32_t previous,uint32_t &status)
	{
		if(stage-1u<2u)status=3;
		else if(stage==3){if(status==4&&previous==4)status=1;else if(status!=1)status=4;}
	}
};
} // namespace libcamera::caihong

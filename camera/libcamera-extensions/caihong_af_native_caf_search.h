/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cstdint>
#include <optional>
namespace libcamera::caihong {
/* Original CafSrchProcess A8FA0. Constructor/input conversion and the outer
 * HAF refocus controller are separate components, not implicit here.
 */
struct NativeCafSearch {
	struct Input { uint32_t firstRun,type; };
	using Output=std::array<int32_t,2>;
	template<class Backend>
	static std::optional<int32_t> process(bool disabled,Input&input,Output&out,Backend&b)
	{
		if(disabled)return 0;
		if(!b.producer(input,out))return std::nullopt;
		if(input.type==2){if(!b.hillClimb(input,out))return std::nullopt;}
		else if(input.type==1){if(!b.fine(input,out))return std::nullopt;}
		input.firstRun=0;return 1;
	}
};
} // namespace libcamera::caihong

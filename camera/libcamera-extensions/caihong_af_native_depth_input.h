/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <bit>
#include <cstdint>
namespace libcamera::caihong {
/* Original B93C0 raw depth-channel input conversion. The presence of this
 * software channel does not establish physical sensor PD/ToF capability. */
struct NativeDepthInput {
	struct State {uint32_t defocus,confidence,word8;uint8_t type,flag;};
	struct Input {uint32_t defocus,confidence,word12;uint8_t type,flag;};
	static void update(State&s,const Input&i,uint32_t enabled,int16_t&offset)
	{
		if(!enabled)offset=0;
		s.defocus=i.defocus-uint32_t(int32_t(offset));s.confidence=i.confidence;s.word8=i.word12;s.type=i.type;s.flag=i.flag;
	}
};
} // namespace libcamera::caihong

/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <cstdint>
#include <optional>
namespace libcamera::caihong {
/* Native4820C/4A5F0/4A3EC. Primary virtual operations remain explicit children;
 * each child may update its caller-owned result/state before publication.
 */
struct NativeCafPrimaryInterface {
	struct Result { uint32_t target,field248;uint8_t field252;uint32_t type,field260;uint8_t step;uint32_t rangeLow,rangeHigh; };
	struct State { Result result;uint32_t first,stage,subtype,gate,selector; };
	struct Frame { uint32_t target,field13420,type,field13432,field13436,step,rangeLow,rangeHigh,mode,enabled,status; };
	template<class Backend> static bool step(State&s,Frame&f,Backend&b)
	{
		if(!b.step(s,f))return false;
		f.field13420=s.result.field248;f.type=s.result.type;f.step=s.result.step;
		f.field13436=s.result.field260;f.rangeHigh=s.result.rangeHigh;f.rangeLow=s.result.rangeLow;
		f.target=s.result.target;f.field13432=s.result.field252;
		if(s.selector==1||s.selector==2)s.subtype=s.selector;
		return true;
	}
	template<class Backend> static std::optional<uint64_t> enter(State&s,Frame&f,Backend&b)
	{
		s.first=0;s.stage=1;return b.enter(s,f);
	}
	template<class Backend> static bool finish(State&s,Frame&f,Backend&b)
	{
		if(f.status==4){if(!b.reset(s,f))return false;if(f.mode-1u>=2u)f.enabled=0;}
		return true;
	}
};
/* NativeB26F0's selection order, including channelA when both flags are off. */
struct NativePrimaryMonitorDispatch {
	template<class Backend> static bool process(uint32_t channelA,uint32_t channelB,Backend&b)
	{
		if(channelA==1&&channelB==1){if(!b.channelA()||!b.channelB())return false;}
		else if(channelB==1){if(!b.channelB())return false;}
		else if(!b.channelA())return false;
		return b.mix();
	}
};
} // namespace libcamera::caihong

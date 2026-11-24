/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_hsf_history.h"
#include <algorithm>
#include <cstddef>
#include <span>
namespace libcamera::caihong {
/* Original B02E8 reset, B0538/A9750 profile selection, AE560 initialization,
 * AFEC0 result publication and ADCC0 producer orchestration.
 * Buffer spans are existing serialized state, not native pointer dereferences.
 */
struct NativeHsfProducer {
	struct ResetState {
		std::span<std::byte> history, statistics, fits;
		NativeHsfHistory::Information information;
		uint32_t mode;
	};
	static bool clear(ResetState &s)
	{
		if(s.history.size()!=14528 || s.statistics.size()!=48 || s.fits.size()!=112)return false;
		std::fill(s.history.begin(),s.history.end(),std::byte{});
		std::fill(s.statistics.begin(),s.statistics.end(),std::byte{});
		std::fill(s.fits.begin(),s.fits.end(),std::byte{});
		s.information.noisy=s.information.hasCandidate=s.information.noisyCount=s.information.consecutive=0;
		s.information.noisyFraction=0;s.mode=0;return true;
	}
	struct ProfileState { uintptr_t commonBase,hillClimbBase,active;std::array<uintptr_t,3> profiles;uint32_t mode; };
	static bool profile(ProfileState&s,uint32_t mode)
	{
		if(mode>2 || (mode==2?!s.hillClimbBase:!s.commonBase))return false;
		uintptr_t p=mode==2?s.hillClimbBase+704:s.commonBase+24;
		s.profiles[mode]=p;s.mode=mode;s.active=p;return true;
	}
	struct Initialization {
		int32_t requestedCapacity;
		uint32_t capacity, appendCapacity, currentPositionBits, initialPositionBits;
		uint32_t focusBits, initialFocusBits, raw392Bits, initialMetricBits, direction;
	};
	template<class Backend>
	static bool initialize(Initialization&s,uint32_t mode,Backend&b)
	{
		if(!b.clear(s)||!b.profile(s,mode))return false;
		s.capacity=s.appendCapacity=uint32_t(std::clamp(s.requestedCapacity,5,100));
		s.initialPositionBits=s.currentPositionBits;s.initialFocusBits=s.focusBits;
		s.initialMetricBits=s.raw392Bits;s.direction=0;return true;
	}
	struct Published { int16_t selected,confidence; uint32_t hasCandidate,candidate,quality; };
	template<class Backend>
	static bool decide(Published&s,Backend&b)
	{
		if(!b.sort(s)||!b.normalize(s)||!b.select(s))return false;
		if(s.selected<0)s.hasCandidate=0;
		else{s.hasCandidate=1;s.candidate=uint16_t(s.selected);s.quality=uint32_t(int32_t(s.confidence));}
		return true;
	}
	struct InputState { bool tuningPresent,firstRun,statisticsPresent; };
	template<class Backend>
	static bool process(InputState&s,bool incoming,uint32_t mode,Backend&b)
	{
		if(incoming&&!b.copyInput(s))return false;
		if(!s.tuningPresent)return true;
		if(s.firstRun&&!b.initialize(s,mode))return false;
		if(s.statisticsPresent&&!b.statistics(s))return false;
		return b.history(s)&&b.decide(s);
	}
};
} // namespace libcamera::caihong

/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_watchers.h"
#include <bit>
namespace libcamera::caihong {
/* Original B5248/B5B38/B5F80 ToF-channel orchestration and counters.
 * Channel existence is not a claim of physical sensor capability. */
struct NativeTofWatcher {
	using Watchers=NativeFocusWatchers;
	struct State {
		uint8_t byte0,byte1,confidence;uint16_t distance;
		uint32_t changed,stable,accepted;
		Watchers::Filter distanceChange,high,mid;
		std::array<uint16_t,50>history;
		int32_t index;uint32_t stableCount;uint16_t confidenceCount;uint32_t badCount;
	};
	struct Frame {uint8_t byte0,byte1,confidence,selected;uint16_t distance,current;uint32_t enabled,mode;uintptr_t context;};
	struct Configuration {
		Watchers::Configuration distance,high,mid;
		uint8_t lookback,spread,stableFrames;
		uint32_t confidenceFrames,modeFrames;
	};
	static int32_t signedByte(uint16_t value){return int32_t(std::bit_cast<int8_t>(uint8_t(value)));}
	static bool stable(State&s,const Configuration&c)
	{
		int32_t at=s.index;uint16_t high=s.history[size_t(at)],low=high;
		for(unsigned i=0;i<c.lookback;++i){uint16_t value=s.history[size_t(at<0?at+50:at)];--at;
			uint16_t minimum=signedByte(value)>=signedByte(low)?low:value;
			if(signedByte(high)>=signedByte(value))low=minimum;else high=uint16_t((high&0xff00u)|uint8_t(value));
		}
		int32_t difference=signedByte(high)-signedByte(low);if(difference<0)difference=-difference;
		s.stableCount=difference<int32_t(c.spread)?s.stableCount+1u:0u;
		return s.stableCount>c.stableFrames;
	}
	static bool confidence(State&s,const Configuration&c,uint32_t mode,bool high,bool mid)
	{
		s.confidenceCount=(high||mid)?uint16_t(s.confidenceCount+1u):0;
		int32_t threshold=signedByte(uint16_t(c.confidenceFrames+(mode?uint8_t(c.modeFrames):0u)));
		return int32_t(std::bit_cast<int16_t>(s.confidenceCount))>threshold;
	}
	static std::optional<uint64_t> process(State&s,const Frame&f,const Configuration&c)
	{
		if(s.index<0||s.index>=50||c.lookback>50)return std::nullopt;
		s.byte0=f.byte0;s.byte1=f.byte1;s.confidence=f.confidence;s.distance=f.distance;
		s.distanceChange.config=c.distance;s.high.config=c.high;s.mid.config=c.mid;
		s.history[size_t(s.index)]=s.confidence<=49?s.history[size_t(s.index?s.index-1:49)]:s.distance;
		s.stable=stable(s,c);uint64_t result=f.context;
		if(f.enabled==1){
			auto high=Watchers::update(s.high,float(s.confidence));if(!high)return std::nullopt;
			auto mid=Watchers::update(s.mid,float(s.confidence));if(!mid)return std::nullopt;
			s.accepted=confidence(s,c,f.mode,*high,*mid);
			auto change=Watchers::update(s.distanceChange,float(int32_t(s.distance)-int32_t(f.current)));if(!change)return std::nullopt;
			result=*change;s.changed=*change&&s.stable;
		}else s.accepted=s.changed=0;
		if(s.confidence>99||f.selected)s.badCount=0;else {uint32_t next=s.badCount+1u;s.badCount=next<8u?next:8u;}
		if(s.badCount>=8)s.accepted=s.changed=0;
		s.index=s.index+1<=49?s.index+1:0;return result;
	}
};
} // namespace libcamera::caihong

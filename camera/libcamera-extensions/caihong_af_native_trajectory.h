/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_transitions.h"
#include <algorithm>
#include <array>
#include <optional>
namespace libcamera::caihong {
/* Native 4685C frame-skip trajectory. Configuration uses the original selected
 * tuning and immutable native curve tables. Invalid array/negative-index
 * domains are rejected before publishing; no guessed motion constants.
 */
struct NativeFocusTrajectory {
	struct State { std::array<uint16_t,13> targets;uint8_t count;int32_t target; };
	struct Frame { uint16_t position;int32_t target;int64_t exposure;int8_t fps;bool fixedDuration;uint8_t monitorType; };
	struct Configuration {
		uint8_t delay;
		uint16_t exposurePeriod;
		int8_t points;
		std::array<uint16_t,5> thresholds; // index0 is original element[-1]
		std::array<int16_t,5> durations;
		int32_t fixedMilliseconds;
		bool forceDelay;
		std::array<float,4> curve,knots;
	};
	static std::optional<State> build(const State &before,const Frame &f,const Configuration &c)
	{
		if(c.delay>9||c.points<0||c.points>4||f.exposure<0)return std::nullopt;
		int delay=std::min(int(c.delay),9-int(c.delay));
		if(c.forceDelay&&!delay&&f.monitorType==1)delay=1;
		int32_t difference=NativeFocusTransitions::wrappedDifference(f.target,f.position);
		uint16_t distance=uint16_t(NativeFocusTransitions::nativeMagnitude(difference));
		int64_t milliseconds;
		if(f.fixedDuration)milliseconds=c.fixedMilliseconds;
		else {
			if(f.fps<=0)return std::nullopt;
			milliseconds=int64_t(float(1000.0/double(f.fps)));
		}
		unsigned index=0;
		while(index<unsigned(c.points)&&c.thresholds[index+1]<=distance)++index;
		int32_t duration;
		if(index==unsigned(c.points))duration=c.durations[index];
		else {
			float product=float(int32_t(c.durations[index+1])-c.durations[index])*float(int32_t(distance)-c.thresholds[index]);
			float value=product/float(int32_t(c.thresholds[index+1])-c.thresholds[index]);
			duration=NativeFocusTransitions::nativeFloatToInt(value+float(c.durations[index]));
		}
		int64_t exposure=f.exposure/1000000;
		uint16_t extra=c.exposurePeriod?uint16_t(exposure/c.exposurePeriod):0;
		if(milliseconds<0||milliseconds>INT64_MAX-extra)return std::nullopt;
		int64_t denominator=milliseconds+extra;
		int64_t numerator=exposure+std::bit_cast<int16_t>(uint16_t(duration));
		int64_t quotient=denominator?numerator/denominator:0;
		int8_t low=std::bit_cast<int8_t>(uint8_t(quotient));
		int count=!distance?0:(low>=8?8:int(low));
		if(count<0||delay+count>=int(before.targets.size()))return std::nullopt;
		State s=before;
		float progress=0;
		float step=1.0f/float(count+1);
		int16_t delta=std::bit_cast<int16_t>(uint16_t(uint32_t(f.target)-f.position));
		for(int j=count;j>=1;--j){
			progress=progress+step;
			unsigned segment=progress<=0.33f?1:progress<=0.66f?2:3;
			float upper=segment==1?0.33f:segment==2?0.66f:1.0f;
			float product=(c.curve[segment]-c.curve[segment-1])*(progress-c.knots[segment-1]);
			float ratio=product/(upper-c.knots[segment-1])+c.curve[segment-1];
			int32_t movement=NativeFocusTransitions::nativeFloatToInt(ratio*float(delta));
			s.targets[j+delay]=uint16_t(uint32_t(f.position)+uint32_t(movement));
		}
		for(int j=delay;j>=1;--j)s.targets[j]=uint16_t(f.target);
		s.targets[0]=uint16_t(f.target);s.count=uint8_t(delay+count);s.target=s.targets[s.count];return s;
	}
};
} // namespace libcamera::caihong

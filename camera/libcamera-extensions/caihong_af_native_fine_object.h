/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_transitions.h"
#include <array>
#include <optional>
namespace libcamera::caihong {
/* Separate original CAF fine object, 9705C and its complete search/motion leaves.
 * This is distinct from the HC fine phase. Inputs/tuning are decoded by caller.
 */
struct NativeFineObject {
	struct State {
		int32_t current,minimum,maximum,rangeLow,rangeHigh,step;
		float brightness,value;
		uint32_t firstRun,alternate,reversed,ready,count,decreases;
		int32_t passes,direction,status,start,end,target,dropThreshold,peakIndex;
		float peakValue;
		std::array<int32_t,100> positions;
		std::array<float,100> values,ratios;
		uint32_t arrived,returning;
		int32_t destination;
	};
	struct Configuration {
		float decreasing,increasing,peakRatio,alternatePeakRatio;
		int32_t brightDrop,darkBrightness,darkDrop,passes,rangeThreshold;
		float rangeBrightness,rangeFraction,alternateExtend;
		int32_t returnMultiplier;
	};
	static int32_t add(int32_t a,int32_t b){return std::bit_cast<int32_t>(uint32_t(a)+uint32_t(b));}
	static int32_t sub(int32_t a,int32_t b){return NativeFocusTransitions::wrappedDifference(a,b);}
	static int32_t neg(int32_t a){return std::bit_cast<int32_t>(0u-uint32_t(a));}
	static int32_t abs(int32_t a){return NativeFocusTransitions::nativeMagnitude(a);}
	static int32_t clamp(int32_t v,int32_t low,int32_t high){return v>high?high:v<low?low:v;}
	static int32_t bound(int32_t v,int32_t low,int32_t high){int32_t r=v<=high?v:high;return v<low?low:r;}
	static void reset(State&s)
	{
		s.decreases=s.ready=s.count=s.arrived=s.returning=0;s.destination=0;s.peakIndex=0;s.peakValue=0;
	}
	static std::optional<bool> sample(State&s,const Configuration&c)
	{
		if(int32_t(s.count)>=100)return false;
		if(s.count>=100)return std::nullopt;
		uint32_t i=s.count;s.values[i]=s.value;s.positions[i]=s.current;
		if(i){float ratio=s.value/s.values[i-1];s.ratios[i]=ratio;
			if(!(ratio>c.decreasing))++s.decreases;
			else if(ratio>=c.increasing)s.decreases=0;
		}else s.ratios[0]=-1;
		if(s.value>=s.peakValue){s.peakValue=s.value;s.peakIndex=int32_t(i);}
		s.ready=1;return true;
	}
	static void start(State&s,const Configuration&c)
	{
		int32_t low=s.rangeLow,high=s.rangeHigh,current=s.current,near,far;
		s.reversed=0;s.passes=c.passes;
		bool increasing=current<low || (!(current>high)&&sub(current,low)<=sub(high,current));
		s.direction=increasing?1:2;near=increasing?low:high;far=increasing?high:low;
		if(far>c.rangeThreshold && s.brightness>c.rangeBrightness){
			float half=float(sub(far,near))*0.5f;
			int32_t adjustment=NativeFocusTransitions::nativeFloatToInt(std::fma(c.rangeFraction,half,-half));
			near=sub(near,adjustment);far=add(far,adjustment);
		}
		s.start=clamp(near,low,high);s.end=clamp(far,low,high);s.target=s.start;s.status=1;reset(s);
	}
	static std::optional<int32_t> interpolate(const State&s)
	{
		int32_t i=s.peakIndex;if(i<0||i>=100)return std::nullopt;
		if(!i||uint32_t(i)==s.count)return s.positions[i];
		if(i+1>=100)return std::nullopt;
		int32_t p=s.positions[i],left=s.positions[i-1],right=s.positions[i+1],dx=sub(p,left);
		if(p==left||p==right)return p;
		float delta=s.peakValue-s.values[i-1];
		float a=std::fma(delta,float(sub(right,left)),(s.values[i-1]-s.values[i+1])*float(dx))/
		        ((float(sub(right,left))*float(dx))*float(sub(p,right)));
		return NativeFocusTransitions::nativeFloatToInt(std::fma(a,float(add(left,p)),-delta/float(dx))/(a+a));
	}
	static bool returnToPeak(State&s,const Configuration&c)
	{
		if(!s.returning){auto p=interpolate(s);if(!p)return false;s.destination=*p;}
		int32_t step=std::bit_cast<int32_t>(uint32_t(s.step)*uint32_t(c.returnMultiplier));
		if(abs(sub(s.destination,s.current))<=step){s.target=s.destination;s.arrived=1;s.returning=0;}
		else{s.target=add(s.current,s.destination<s.current?neg(step):step);s.returning=1;}
		return true;
	}
	static bool reverse(State&s)
	{
		if(s.peakIndex<0||s.peakIndex>=100)return false;
		bool increase=s.direction==1;uint32_t span=uint32_t(abs(sub(s.start,s.end)));
		span>>=(s.passes==1&&s.peakIndex!=0);
		int32_t delta=std::bit_cast<int32_t>(span);
		if(increase)delta=neg(delta);
		int32_t start=s.peakIndex?add(s.positions[s.peakIndex],increase?s.step:neg(s.step)):s.current;
		s.direction=increase?2:1;s.start=start;s.reversed=1;s.passes=sub(s.passes,1);
		s.end=bound(add(start,delta),s.minimum,s.maximum);s.target=start;reset(s);return true;
	}
	static void extend(State&s,const Configuration&c)
	{
		uint32_t span=uint32_t(abs(sub(s.start,s.end)))>>(s.passes==1&&!s.reversed);
		int32_t distance=std::bit_cast<int32_t>(span);
		if(s.alternate)distance=NativeFocusTransitions::nativeFloatToInt(float(distance)/c.alternateExtend);
		int32_t delta=s.direction==1?distance:neg(distance);
		s.end=bound(add(s.end,delta),s.minimum,s.maximum);s.passes=sub(s.passes,1);
		s.target=add(s.current,s.direction==1?s.step:neg(s.step));
	}
	static bool advance(State&s,const Configuration&c)
	{
		if(s.returning)return returnToPeak(s,c);
		int32_t current=s.current,step=s.step,end=s.end,peak=s.peakIndex;
		s.dropThreshold=s.brightness>float(c.darkBrightness)?c.brightDrop:c.darkDrop;
		int32_t half=step>>1;
		bool boundary=s.direction==2?sub(current,half)<end:s.direction==1&&add(current,half)>end;
		if(s.start==s.end)return returnToPeak(s,c);
		float ratio=s.peakValue/s.values[0],threshold=s.alternate?c.alternatePeakRatio:c.peakRatio;
		bool decrease=int32_t(s.decreases)>=s.dropThreshold;
		if(decrease){
			if((!peak||!(ratio>threshold))&&s.passes){if(!reverse(s))return false;}
			else if(!returnToPeak(s,c))return false;
		}else if(!boundary)s.target=add(current,s.direction==1?step:neg(step));
		else if(end==s.maximum||end==s.minimum){
			if(s.passes&&!s.reversed){if(!reverse(s))return false;}
			else if(!returnToPeak(s,c))return false;
		}else if(!s.passes){if(!returnToPeak(s,c))return false;}
		else extend(s,c);
		s.target=clamp(s.target,s.minimum,s.maximum);return true;
	}
	struct Output { int32_t result,status,position; };
	static std::optional<Output> process(State&s,const Configuration&c)
	{
		if(s.minimum==s.rangeHigh){int32_t current=s.current;reset(s);return Output{0,4,current};}
		if(s.firstRun)start(s,c);
		else if(s.status==1){
			if(s.arrived&&s.target==s.current)s.status=2;
			else{auto accepted=sample(s,c);if(!accepted)return std::nullopt;
				if(*accepted){if(!advance(s,c))return std::nullopt;if(s.ready==1){s.ready=0;++s.count;}}
				else{s.status=4;s.target=s.current;reset(s);}
			}
		}
		return Output{1,s.status,s.target};
	}
};
} // namespace libcamera::caihong

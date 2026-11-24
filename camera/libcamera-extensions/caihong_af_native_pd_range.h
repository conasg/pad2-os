/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_transitions.h"
#include <optional>
#include <span>
namespace libcamera::caihong {
/* Native8BB68 fine-search window. Selected OEM tables are inputs; libm log10f
 * remains a platform dependency rather than an invented approximation.
 */
struct NativePdRange {
	struct State { int32_t target,low,high;uint32_t direction;uint8_t step; };
	struct Frame { uint16_t current;int32_t minimum,maximum;float field3540; };
	struct Configuration {
		uint32_t extend;
		int32_t multiplier;
		float stretch;
		std::span<const int32_t> steps,thresholds;
		std::span<const float> factors;
	};
	static int32_t sub(int32_t a,int32_t b){return NativeFocusTransitions::wrappedDifference(a,b);}
	static int32_t add(int32_t a,int32_t b){return std::bit_cast<int32_t>(uint32_t(a)+uint32_t(b));}
	static int32_t integer(float x){return NativeFocusTransitions::nativeFloatToInt(x);}
	static std::optional<State> build(State s,const Frame&f,const Configuration&c)
	{
		if(c.steps.empty()||c.steps.size()>2||c.thresholds.empty()||c.thresholds.size()>5||c.thresholds.size()!=c.factors.size())return std::nullopt;
		for(size_t i=1;i<c.thresholds.size();++i)if(c.thresholds[i]<=c.thresholds[i-1])return std::nullopt;
		int32_t metric=integer(std::log10(f.field3540)*20.0f);
		float factor;
		if(c.thresholds.front()>=metric)factor=c.factors.front();
		else if(c.thresholds.back()<=metric)factor=c.factors.back();
		else {
			size_t upper=1;while(c.thresholds[upper]<metric)++upper;
			float product=(c.factors[upper]-c.factors[upper-1])*float(sub(metric,c.thresholds[upper-1]));
			factor=product/float(sub(c.thresholds[upper],c.thresholds[upper-1]))+c.factors[upper-1];
		}
		int32_t step=c.steps.front();
		int32_t span=sub(f.maximum,f.minimum),remaining=sub(f.maximum,int32_t(f.current));
		if(span&&remaining){
			float ratio=float(NativeFocusTransitions::nativeMagnitude(remaining))/float(NativeFocusTransitions::nativeMagnitude(span));
			if(ratio>=0){
				if(ratio>=1)step=c.steps.back();
				else if(ratio>0)step=integer(std::fma(ratio,float(sub(c.steps.back(),c.steps.front())),float(c.steps.front())));
			}
		}
		float center=float(s.target)+0.5f;
		float radius=(factor*0.5f)*(float(step)*float(c.multiplier));
		int32_t low=integer(center-radius),high=integer(center+radius);
		if(c.extend){
			if(low>int32_t(f.current))low=sub(low,integer(c.stretch*float(sub(low,int32_t(f.current)))));
			else if(int32_t(f.current)>high)high=add(high,integer(c.stretch*float(sub(int32_t(f.current),high))));
		}
		int32_t shifted= sub(add(high,f.minimum),low);
		if(low<f.minimum){low=f.minimum;high=shifted;}
		s.low=high<=f.maximum?low:sub(add(low,f.maximum),high);s.high=high<=f.maximum?high:f.maximum;
		s.step=uint8_t(step);s.direction=s.target<=int32_t(f.current)?1:2;return s;
	}
};
} // namespace libcamera::caihong

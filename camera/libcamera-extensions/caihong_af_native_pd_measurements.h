/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_pd_range.h"
namespace libcamera::caihong {
/* Native899C8 move-percentage table,894FC touch-ROI distance and
 * 8AAA4/8B244 history estimators. No tuning defaults are introduced here. */
struct NativePdMeasurements {
	using Arithmetic=NativePdRange;
	struct Point { float defocus,percent; };
	static std::optional<float> movePercent(int32_t defocus,std::span<const Point>table)
	{
		/* Native indices narrow to signed8bit. Only the bounded ordered domain
		 * is supported; reject malformed tables before reading past them. */
		if(table.empty()||table.size()>63)return std::nullopt;
		for(size_t i=0;i<table.size();++i)if(!std::isfinite(table[i].defocus)||(i&&table[i].defocus<=table[i-1].defocus))return std::nullopt;
		float value=float(NativeFocusTransitions::nativeMagnitude(defocus));
		if(table.front().defocus>=value)return table.front().percent;
		if(table.back().defocus<value)return table.back().percent;
		size_t upper=1;while(table[upper].defocus<value)++upper;
		float product=(value-table[upper-1].defocus)*(table[upper].percent-table[upper-1].percent);
		return product/(table[upper].defocus-table[upper-1].defocus)+table[upper-1].percent;
	}
	static float roiDistance(uint32_t x,uint32_t y,uint32_t width,uint32_t height,uint32_t sensorHeight)
	{
		auto half=[](uint32_t n){return uint32_t(float(n)*0.5f);};
		uint32_t center=half(sensorHeight),dx=x+half(width)-center,dy=y+half(height)-center;
		/* Original uses wrapping32bit squares before converting to double. */
		return float(std::sqrt(double(dx*dx+dy*dy))/std::sqrt(double(2u*center*center)));
	}
	static int32_t divide(int32_t value,int32_t divisor)
	{ if(!divisor)return 0;if(value==INT32_MIN&&divisor==-1)return value;return value/divisor; }
	static int32_t narrow(int32_t n){return int32_t(std::bit_cast<int16_t>(uint16_t(n)));}
	static std::optional<int32_t> estimate(std::span<int32_t>history,uint32_t count,uint16_t current,int32_t defocus,int32_t minimum,int32_t maximum,bool removeOutlier)
	{
		if(history.empty()||history.size()>10)return std::nullopt;
		if(!count)for(auto&v:history)v=-9999;
		int32_t target=narrow(Arithmetic::add(current,defocus));
		if(minimum>target)target=narrow(minimum);else if(maximum<target)target=narrow(maximum);
		for(size_t i=1;i<history.size();++i)history[i-1]=history[i];
		history.back()=target;
		uint32_t sum=0;for(int32_t v:history)sum+=uint32_t(v);
		int32_t mean=divide(std::bit_cast<int32_t>(sum),int32_t(history.size()));
		if(!removeOutlier)return mean;
		/* Original keeps its maximum deviation and selected index in signed16
		 * registers. Preserve narrowing even for synthetic extreme histories. */
		int16_t deviation=0,selected=-1;
		for(size_t i=0;i<history.size();++i){int32_t d=NativeFocusTransitions::nativeMagnitude(Arithmetic::sub(history[i],mean));if(d>deviation){deviation=std::bit_cast<int16_t>(uint16_t(d));selected=int16_t(i);}}
		if(deviation||selected!=-1)return divide(std::bit_cast<int32_t>(sum-uint32_t(history[size_t(selected)])),int32_t(history.size())-1);
		return mean;
	}
};
} // namespace libcamera::caihong

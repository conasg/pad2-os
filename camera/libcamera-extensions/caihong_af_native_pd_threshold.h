/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_pd_range.h"
namespace libcamera::caihong {
/* Native8A6A0. The two selected tuning tables share the first table's knots;
 * optional near-range replacements are supplied by the original frame inputs. */
struct NativePdThreshold {
	using Arithmetic=NativePdRange;
	struct Point { int32_t threshold,value; };
	struct Frame { float gain;int32_t confidence,high,low;bool replace;std::array<int32_t,3>lower,upper; };
	static std::optional<uint32_t> select(const Frame&f,std::span<Point>lower,std::span<Point>upper)
	{
		if(lower.empty()||lower.size()!=upper.size()||lower.size()>64||std::isnan(f.gain)||f.gain<0)return std::nullopt;
		for(size_t i=1;i<lower.size();++i)if(lower[i].threshold<=lower[i-1].threshold)return std::nullopt;
		if(f.replace){if(lower.size()<3)return std::nullopt;for(size_t i=0;i<3;++i){lower[i].value=f.lower[i];upper[i].value=f.upper[i];}}
		float metric=std::log10(f.gain)*20.0f;int32_t low,high;
		if(metric<=float(lower.front().threshold)){low=lower.front().value;high=upper.front().value;}
		else if(metric>=float(lower.back().threshold)){low=lower.back().value;high=upper.back().value;}
		else {
			size_t i=1;while(metric>float(lower[i].threshold))++i;
			float ratio=(metric-float(lower[i-1].threshold))/float(Arithmetic::sub(lower[i].threshold,lower[i-1].threshold));
			low=Arithmetic::integer(std::fma(ratio,float(Arithmetic::sub(lower[i].value,lower[i-1].value)),float(lower[i-1].value)));
			high=Arithmetic::integer(std::fma(ratio,float(Arithmetic::sub(upper[i].value,upper[i-1].value)),float(upper[i-1].value)));
		}
		if(f.confidence>=f.high)return uint32_t(high);
		if(f.confidence<=f.low)return uint32_t(low);
		float product=float(Arithmetic::sub(high,low))*float(Arithmetic::sub(f.confidence,f.low));
		return uint32_t(Arithmetic::integer(product/float(Arithmetic::sub(f.high,f.low))+float(low)));
	}
};
} // namespace libcamera::caihong

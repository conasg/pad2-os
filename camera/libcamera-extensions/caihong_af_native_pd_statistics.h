/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cmath>
#include <optional>
#include <span>
namespace libcamera::caihong {
/* Original DBCA8/DC0E0/DC6E4/DCB34 finite, initialized sample domain.
 * Preserve original sorting truncation and ARM SIMD accumulation order. */
struct NativePdStatistics {
	static bool valid(std::span<const float>samples)
	{if(samples.empty()||samples.size()>20)return false;for(float x:samples)if(!std::isfinite(x))return false;return true;}
	static std::optional<float> order(std::span<const float>samples,size_t rank)
	{
		if(!valid(samples)||rank>=samples.size())return std::nullopt;
		std::array<float,20>sorted{};for(size_t i=0;i<samples.size();++i)sorted[i]=samples[i];
		for(size_t i=1;i<samples.size();++i){float key=std::trunc(sorted[i]);size_t j=i;while(j&&sorted[j-1]>key){sorted[j]=sorted[j-1];--j;}sorted[j]=key;}
		return sorted[rank];
	}
	static std::optional<float> mean(std::span<const float>samples)
	{
		if(!valid(samples))return std::nullopt;
		size_t end=samples.size()/8*8;std::array<float,4>a{},b{};
		for(size_t i=0;i<end;i+=8)for(size_t j=0;j<4;++j){a[j]=samples[i+j]+a[j];b[j]=samples[i+4+j]+b[j];}
		float sum=0;if(end){std::array<float,4>c{};for(size_t j=0;j<4;++j)c[j]=b[j]+a[j];sum=(c[0]+c[1])+(c[2]+c[3]);}
		for(size_t i=end;i<samples.size();++i)sum=samples[i]+sum;
		return sum/float(samples.size());
	}
	static std::optional<float> deviation(std::span<const float>samples)
	{
		auto average=mean(samples);if(!average)return std::nullopt;
		size_t end=samples.size()/8*8;std::array<float,4>a{},b{};
		for(size_t i=0;i<end;i+=8)for(size_t j=0;j<4;++j){float x=samples[i+j]-*average,y=samples[i+4+j]-*average;a[j]=std::fma(x,x,a[j]);b[j]=std::fma(y,y,b[j]);}
		float sum=0;if(end){std::array<float,4>c{};for(size_t j=0;j<4;++j)c[j]=b[j]+a[j];sum=(c[0]+c[1])+(c[2]+c[3]);}
		for(size_t i=end;i<samples.size();++i){float d=samples[i]-*average;sum=std::fma(d,d,sum);}
		return std::sqrt(sum/float(samples.size()));
	}
};
} // namespace libcamera::caihong

/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
namespace libcamera::caihong {
/* Original5108C/51874 BF statistic preparation. Preserve the original float
 * reduction order and rank-use flags, including the repeated rank lookup. */
struct NativeRawStatistics {
	struct Cell {uint64_t value,sharpness;uint32_t count;};
	struct Configuration {
		uint32_t mode,selector,scene,gyroEnabled,mixEnabled,cellWeightsEnabled,contrastEnabled;
		float mix,gyroMix,contrastLow,contrastHigh,contrastLowWeight,contrastHighWeight;
		std::span<const float>cellWeights;
		std::array<uint32_t,4>rankKnots;
		std::array<float,4>rankFactors;
	};
	struct Result {float value,normalized,selected;int64_t minimumAverage;};
	template<class Backend>static std::optional<uint64_t> prepare(uint32_t windows,uint8_t type,Backend&b)
	{
		if(windows&&type==2){auto eligible=b.eligible();if(!eligible)return std::nullopt;if(*eligible&&b.enabled())return b.sparse();}
		return b.dense();
	}
	static float arm(float x){return std::isnan(x)?std::bit_cast<float>(uint32_t(0x7fc00000)):x;}
	static float divide(float a,float b){return arm(a/b);}
	static int64_t integer(float x){if(std::isnan(x))return 0;if(double(x)>=9223372036854775808.0)return INT64_MAX;if(double(x)<=-9223372036854775808.0)return INT64_MIN;return int64_t(x);}
	static Result select(const std::array<float,3>&v,const std::array<float,3>&n,const Configuration&c,float alpha,int64_t minimum)
	{
		float value,normalized;
		if(c.mode==2){value=arm(std::fma(v[2]-v[0],alpha,v[0]));normalized=arm(std::fma(n[2]-n[0],alpha,n[0]));}
		else if(c.mode==1){value=arm(std::fma(v[0]-v[2],alpha,v[2]));normalized=arm(std::fma(n[0]-n[2],alpha,n[2]));}
		else {value=arm((v[0]+v[2])*0.5f);normalized=arm((n[0]+n[2])*0.5f);}
		float selected;
		switch(c.selector){case 0:selected=v[0];break;case 1:selected=n[0];break;case 2:selected=v[1];break;case 3:selected=n[1];break;case 4:selected=v[2];break;case 5:selected=n[2];break;case 6:selected=value;break;default:selected=normalized;break;}
		return {value,normalized,selected,minimum};
	}
	static std::optional<Result> sparse(uint8_t grid,int32_t selectedCount,std::span<const int32_t>indices,const std::array<std::span<const Cell>,3>&channels,const Configuration&c)
	{
		std::array<float,3>values{},raw{};std::array<uint32_t,3>counts{};
		if(grid<=36){size_t n=std::min(size_t(grid),selectedCount>0?size_t(selectedCount):0u);if(indices.size()<n)return std::nullopt;
			for(size_t i=0;i<n;++i){int32_t index=indices[i];for(size_t channel=0;channel<3;++channel){if(index<0||size_t(index)>=channels[channel].size())return std::nullopt;const auto&cell=channels[channel][size_t(index)];if(cell.count>32){counts[channel]+=cell.count;raw[channel]+=float(cell.value);values[channel]+=float(cell.sharpness);}}}
		}
		std::array<float,3>normalized{};for(size_t channel=0;channel<3;++channel)normalized[channel]=divide(values[channel]*float(counts[channel]),std::fmax(raw[channel],1.0f)*float(selectedCount));
		return select(values,normalized,c,c.mix,0);
	}
	struct Ranked {uint64_t value;bool used;};
	static uint32_t takeRank(uint64_t value,std::span<Ranked>sorted)
	{
		uint32_t rank=0;for(size_t i=0;i<sorted.size()&&sorted[i].value<=value;++i)if(sorted[i].value==value&&!sorted[i].used){rank=uint32_t(i);sorted[i].used=true;}return rank;
	}
	static float rankFactor(uint32_t rank,const Configuration&c)
	{
		float factor=c.rankFactors[0];
		if(rank>c.rankKnots[0]){
			factor=c.rankFactors[3];if(rank<=c.rankKnots[3]){size_t upper=1;while(rank>c.rankKnots[upper])++upper;uint32_t numerator=rank-c.rankKnots[upper-1];int32_t denominator=std::bit_cast<int32_t>(c.rankKnots[upper]-c.rankKnots[upper-1]);float product=(c.rankFactors[upper]-c.rankFactors[upper-1])*float(numerator);factor=product/float(denominator)+c.rankFactors[upper-1];}
		}return factor>0?factor:1.0f;
	}
	static std::optional<Result> dense(uint8_t grid,bool frameMatches,const std::array<std::span<const Cell>,3>&channels,const Configuration&c)
	{
		if(c.cellWeights.size()>36)return std::nullopt;
		size_t n=grid<=36&&frameMatches?grid:0;
		for(auto channel:channels)if(channel.size()<n)return std::nullopt;
		bool ranked=c.scene==1&&c.gyroEnabled;
		if(ranked&&n)for(size_t i=1;i<4;++i)if(c.rankKnots[i]<=c.rankKnots[i-1])return std::nullopt;
		std::array<std::array<float,36>,3>weights{};
		for(size_t k=0;k<3;++k)for(size_t i=0;i<n;++i){weights[k][i]=channels[k][i].count>32?1.0f:0.0f;if(c.cellWeightsEnabled)weights[k][i]*=i<c.cellWeights.size()?c.cellWeights[i]:(i==0?1.0f:0.0f);}
		if(c.contrastEnabled&&n){float weight=0;for(size_t i=0;i<n;++i){const auto&cell=channels[0][i];int32_t quotient=cell.count?std::bit_cast<int32_t>(uint32_t(cell.value/cell.count)):1;float contrast=float(quotient>1?quotient:1);if(c.contrastLow>contrast)weight=c.contrastLowWeight;else if(!(c.contrastHigh>=contrast))weight=c.contrastHighWeight;weights[0][i]*=weight;}}
		if(ranked&&n){
			std::array<Ranked,36>a{},b{};for(size_t i=0;i<n;++i){a[i]={channels[0][i].sharpness,false};b[i]={channels[2][i].sharpness,false};}
			std::stable_sort(a.begin(),a.begin()+n,[](const Ranked&x,const Ranked&y){return x.value<y.value;});std::stable_sort(b.begin(),b.begin()+n,[](const Ranked&x,const Ranked&y){return x.value<y.value;});
			for(size_t i=0;i<n;++i){uint64_t first=channels[0][i].sharpness,last=channels[2][i].sharpness;
				if(first>32){weights[0][i]*=rankFactor(takeRank(first,{a.data(),n}),c);weights[1][i]*=rankFactor(takeRank(first,{a.data(),n}),c);}
				if(last>32)weights[2][i]*=rankFactor(takeRank(last,{b.data(),n}),c);
			}
		}
		std::array<float,3>values{},normalized{};std::array<int64_t,3>averages{};
		for(size_t k=0;k<3;++k){
			std::array<float,2>raw{},sum{},weight{};std::array<uint32_t,2>count{};size_t pairs=n/2*2;
			for(size_t i=0;i<pairs;++i){size_t j=i%2;const auto&cell=channels[k][i];bool valid=cell.count>32;float w=valid?weights[k][i]:-0.0f;float r=valid?float(cell.value):-0.0f;float v=valid?w*float(cell.sharpness):-0.0f;raw[j]+=r;sum[j]+=v;weight[j]+=w;if(valid)count[j]+=cell.count;}
			float r=raw[1]+raw[0],v=sum[1]+sum[0],w=weight[1]+weight[0];uint32_t total=count[1]+count[0];
			if(pairs<n){const auto&cell=channels[k][pairs];if(cell.count>32){total+=cell.count;float last=weights[k][pairs];w=last+w;r+=float(cell.value);v=std::fma(last,float(cell.sharpness),v);}}
			values[k]=divide(v*float(n),std::fmax(w,1.0f));normalized[k]=divide(values[k]*float(total),std::fmax(r,1.0f));averages[k]=total?integer(divide(r,float(total))):-1;
		}
		int64_t minimum=-1;for(int64_t x:averages)if(x!=-1&&(minimum==-1||x<minimum))minimum=x;
		float alpha=ranked?c.gyroMix:c.mixEnabled?c.mix:0.5f;
		return select(values,normalized,c,alpha,minimum==-1?0:minimum);
	}
};
} // namespace libcamera::caihong

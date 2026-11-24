/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_hsf_fit.h"
#include "caihong_af_native_hsf_history.h"
#include "caihong_af_native_transitions.h"
#include <algorithm>
namespace libcamera::caihong {
/* Original AA72C fitting-window selection and A9AEC confidence combination.
 * Layout-independent state; every constant/table supplied from original tuning.
 */
struct NativeHsfSelection {
	using Record=NativeHsfHistory::Record;
	struct Fits {
		std::array<int16_t,5> positions{};
		std::array<uint32_t,5> valid{};
		std::array<std::array<float,3>,5> coefficients{};
		std::array<int16_t,5> weights{};
		uint16_t attempts=0, validCount=0;
		int16_t position=0, confidence=0;
	};
	struct State {
		std::array<Record,100> normalized;
		uint32_t count;
		int32_t maximumPosition, selectedPosition;
		uint32_t field14544;
		Fits fits;
	};
	struct Configuration { int32_t minimumSamples, attempts; std::array<uint16_t,5> confidence; };
	struct ConfidenceInput { int32_t latestPosition, maximumPosition; uint32_t direction; uint32_t firstPosition,lastPosition; };
	static bool confidence(Fits &f,const Configuration &c,const ConfidenceInput &in)
	{
		if(!f.validCount){f.position=-1;f.confidence=0;return true;}
		if(!f.attempts){f.position=-1;f.confidence=0;return true;}
		if(f.attempts>5)return false;
		uint16_t base=c.confidence[f.attempts-1];
		int16_t total=0;uint32_t weighted=uint32_t(-1);
		for(uint16_t i=0;i<f.attempts;++i){
			uint16_t p=std::bit_cast<uint16_t>(f.positions[i]);
			if(f.valid[i]==1){
				if(p>1024){f.weights[i]=0;continue;}
				uint16_t w=base;
				if((in.direction==1||in.direction==2)&&(in.lastPosition<p||in.firstPosition>p))w=base>>1;
				if(in.latestPosition==in.maximumPosition)w=base>>1;
				f.weights[i]=std::bit_cast<int16_t>(w);
			}
			total=std::bit_cast<int16_t>(uint16_t(uint16_t(total)+uint16_t(f.weights[i])));
			weighted+=uint32_t(int32_t(f.positions[i])*int32_t(f.weights[i]));
		}
		f.position=total>0?int16_t(weighted/uint32_t(int32_t(total))):-1;
		f.confidence=int16_t(int32_t(total)/int32_t(f.attempts));
		return true;
	}
	template<class Backend>
	static std::optional<int32_t> select(State&s,const Configuration&c,Backend&b)
	{
		if(s.count>100 || c.attempts<1 || c.minimumSamples>100)return std::nullopt;
		int32_t n=int32_t(s.count),attempts=std::min(c.attempts,5),minimum=std::max(c.minimumSamples,3);
		int32_t window=minimum+2*attempts-2,maximumIndex=0,maximumPosition=-1;
		float maximum=0,minimumValue=0;
		std::array<float,100>x{},y{},normalized{};
		for(int32_t i=0;i<n;++i){
			float v=s.normalized[i].focus();int32_t p=s.normalized[i].position();
			if(maximum<v){maximumPosition=p;maximumIndex=i;}
			maximum=std::fmax(maximum,v);
			x[i]=float(p);y[i]=v;
			if(!(minimumValue!=0 && !(minimumValue>v)))minimumValue=v;
		}
		s.maximumPosition=maximumPosition;s.fits={};
		if(minimumValue>=maximum || n<minimum){s.fits.position=-1;return -1;}
		window=std::min(n,window);
		float inv=1.0f/(maximum-minimumValue);
		for(int32_t i=0;i<n;++i)normalized[i]=(y[i]-minimumValue)*inv;
		int32_t last=n-1,half=n/2;
		int32_t right=std::min(maximumIndex+1,last);
		int32_t m=std::max(maximumIndex,1);
		int32_t begin=maximumIndex<=half?m-1:std::max(right,2)-2;
		int32_t end=maximumIndex<=half?std::min(m+1,last):right;
		for(int32_t remaining=attempts;;--remaining,window-=2){
			int32_t first=begin,final=end;
			if(window>=5){
				if(maximumIndex<=1){first=0;final=std::min(window,n)-1;}
				else if(maximumIndex>=n-2){final=right;first=std::max(final-window,-1)+1;}
				else if(maximumIndex<=half){first=std::max(maximumIndex-window/2,0);final=std::min(first+window,n)-1;}
				else{final=std::min(maximumIndex+window/2,last);first=std::max(final-window,-1)+1;}
			}
			if(first<0||final>=n||final-first+1<3)return std::nullopt;
			auto fit=b.fit(std::span<const float>(x).subspan(first,final-first+1),std::span<const float>(normalized).subspan(first,final-first+1));
			if(!fit)return std::nullopt;
			uint16_t i=s.fits.attempts++;s.fits.coefficients[i]=*fit;
			float a=(*fit)[0],bb=(*fit)[1];
			float vertex=-bb/(a+a);
			uint32_t u=std::isnan(vertex)||vertex<=0?0:vertex>=4294967296.0f?UINT32_MAX:uint32_t(vertex);
			int32_t candidate=!(a>=0)?std::bit_cast<int32_t>(u):-1;
			s.fits.positions[i]=int16_t(candidate);
			if(candidate>=s.normalized[0].position()&&candidate<=s.normalized[last].position()){
				s.fits.valid[i]=1;++s.fits.validCount;
			}
			if(remaining==1 || final-first<=minimum)break;
		}
		if(s.fits.validCount){int32_t sum=0;for(unsigned i=0;i<s.fits.attempts;++i)if(s.fits.valid[i]==1)sum+=s.fits.positions[i];s.fits.position=int16_t(sum/s.fits.validCount);}
		else s.fits.position=-1;
		if(!b.confidence(s,c))return std::nullopt;
		s.selectedPosition=s.fits.position;s.field14544=0;
		return int32_t(s.fits.position);
	}
};
} // namespace libcamera::caihong

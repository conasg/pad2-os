/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_transitions.h"
#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <vector>
namespace libcamera::caihong {
/* Native76344 primary grid predicate. Native paired neighbour accumulation is
 * retained because changing its addition order can change threshold decisions.
 */
struct NativeFocusGridPolicy {
	struct Frame { uint32_t width,height,pixelWidth,pixelHeight;float field3528,field3524; };
	struct Configuration { int32_t metricLimit,countLimit;float brightnessLimit,fractionLimit; };
	using Channels=std::array<uint16_t,4>;
	static std::optional<bool> evaluate(const Frame &f,const Configuration &c,std::span<const Channels> saturation,bool present)
	{
		if(f.field3528>=float(c.metricLimit)||f.field3524>=c.brightnessLimit)return false;
		uint64_t size=uint64_t(f.width)*f.height;
		if(f.width>32767||f.height>32767||size>3072||(present&&saturation.size()<size))return std::nullopt;
		std::array<bool,3072> visited{};
		std::array<float,3072> weights{};
		std::vector<uint32_t> candidates;
		float total=0;
		uint32_t pixels=f.pixelWidth*f.pixelHeight,quarter=pixels>>2,aligned=pixels&~3u;
		float reciprocal=1.0f/float(aligned);
		for(uint32_t y=0;y<f.height;++y)for(uint32_t x=0;x<f.width;++x){
			uint32_t i=y*f.width+x;float value=0;
			if(present){const auto &s=saturation[i];if(quarter>=s[0]&&quarter>=s[1]&&quarter>=s[2]&&quarter>=s[3])value=float(aligned-(uint32_t(s[0])+s[1]+s[2]+s[3]))*reciprocal;}
			weights[i]=value;
			if(value>c.fractionLimit){candidates.push_back(i);total=value+total;visited[i]=true;}
		}
		if(int32_t(candidates.size())>c.countLimit)return true;
		if(candidates.empty())return false;
		for(uint32_t i:candidates){
			uint32_t x=i%f.width,y=i/f.width;
			uint32_t x0=x<=1?0:x-1,x1=std::min(x+1,f.width-1),y0=y<=1?0:y-1,y1=std::min(y+1,f.height-1);
			for(uint32_t yy=y0;yy<=y1;++yy){
				uint32_t n=x1-x0+1,xx=x0;
				if(n>=2){
					float secondTotal=0;
					for(;xx+1<=x1;xx+=2){
						uint32_t first=yy*f.width+xx,second=first+1;
						float a=visited[first]?-0.0f:weights[first],b=visited[second]?-0.0f:weights[second];
						visited[first]=visited[second]=true;total=total+a;secondTotal=secondTotal+b;
					}
					total=secondTotal+total;
				}
				for(;xx<=x1;++xx){uint32_t index=yy*f.width+xx;if(!visited[index]){visited[index]=true;total=weights[index]+total;}}
			}
		}
		return c.countLimit<NativeFocusTransitions::nativeFloatToInt(total/c.fractionLimit);
	}
};
} // namespace libcamera::caihong

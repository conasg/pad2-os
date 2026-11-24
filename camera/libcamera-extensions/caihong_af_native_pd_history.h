/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_pd_tracker.h"
#include <bit>
#include <utility>
namespace libcamera::caihong {
/* Native8BFAC five-sample median and8CC40 index advancement. Original sorting
 * is stable descending; fewer than three valid samples leave current unchanged.
 */
struct NativePdHistory {
	struct State { NativePdTracker::Snapshot current;std::array<NativePdTracker::Snapshot,5> samples;std::array<int64_t,5> positions;uint8_t index; };
	static uint32_t next(uint32_t value)
	{
		if(std::bit_cast<int8_t>(uint8_t(value))>4)value-=5;
		return uint8_t(value)>=5?0:value;
	}
	static bool update(State&s,uint16_t currentPosition)
	{
		if(s.index>=5)return false;
		int32_t position=std::bit_cast<int16_t>(currentPosition);
		s.samples[s.index]=s.current;
		s.positions[s.index]=int64_t(std::bit_cast<int32_t>(s.current.words[1]))+position;
		std::array<std::pair<int64_t,size_t>,5> candidates{};size_t count=0;
		for(size_t i=0;i<5;++i)if(s.samples[i].type!=0xff)candidates[count++]={s.positions[i],i};
		if(count>=3){
			for(size_t i=1;i<count;++i){auto value=candidates[i];size_t j=i;while(j&&candidates[j-1].first<value.first){candidates[j]=candidates[j-1];--j;}candidates[j]=value;}
			size_t selected=candidates[count/2].second;s.current=s.samples[selected];
			s.current.words[1]=uint32_t(s.positions[selected])-uint32_t(position);
		}
		s.index=uint8_t(next(uint32_t(s.index)+1));return true;
	}
};
} // namespace libcamera::caihong

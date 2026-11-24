/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <bit>
#include <cstdint>
#include <deque>

namespace libcamera::caihong {
/* Logical contents of native 4E3D4/4EAC8 deques; no dependency on libc++ storage.
 * Focus values stay raw float bits, including the native -1.0 sentinel.
 */
struct NativeCafHistory {
	struct State {
		std::deque<int32_t> pdaf,positions;
		std::deque<uint32_t> focusBits;
		uint8_t misses;
	};
	struct Frame {
		uint32_t stage,previousStatus,status,reset;
		int32_t monitorWord,minPosition,maxPosition;
		uint16_t position,offset;
		uint32_t focusBits;
	};
	static void pdaf(State &s,const Frame &f)
	{
		if(f.reset)s.misses=0;
		if(f.stage-1u>1u){s.misses=0;s.pdaf.clear();return;}
		if(f.monitorWord<0){
			++s.misses;
			if(std::bit_cast<int8_t>(s.misses)>=4){s.misses=0;s.pdaf.clear();}
			return;
		}
		s.misses=0;
		int32_t value=std::bit_cast<int16_t>(uint16_t(f.position+f.offset));
		int32_t clamped=f.minPosition;
		if(f.minPosition<=value)clamped=f.maxPosition>=value?value:f.maxPosition;
		s.pdaf.push_back(std::bit_cast<int16_t>(uint16_t(clamped)));
		if(s.pdaf.size()>=4)s.pdaf.pop_front();
	}
	static void search(State &s,const Frame &f)
	{
		if(f.stage==1&&f.status<=1){s.positions.clear();s.focusBits.clear();}
		if(f.stage-1u<2u||(f.stage==3&&(f.previousStatus==4||f.status==4))){
			s.positions.push_back(std::bit_cast<int16_t>(f.position));
			s.focusBits.push_back(f.focusBits);
			if(f.stage==3&&f.previousStatus==4){s.positions.push_back(-1);s.focusBits.push_back(0xbf800000);}
			while(s.positions.size()>200)s.positions.pop_front();
			while(s.focusBits.size()>200)s.focusBits.pop_front();
		}
	}
};
} // namespace libcamera::caihong

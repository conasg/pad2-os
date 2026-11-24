/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_transitions.h"
#include <array>
namespace libcamera::caihong {
/* Original4AFD0 phase controller,4A7F0/495B4 transitions,497B0 request
 * predicate and499E4 three-position offset history. Virtual primary monitor
 * and unfinished continuation/reset children remain explicit dependencies.
 */
struct NativeCafControl {
	enum class Action { Stop, Finish, Begin, Handoff, Monitor, Primary, Continue };
	struct State { uint32_t stage,gate,first,wait,previousTrigger; uint8_t trigger; };
	struct Frame { uint32_t searchType,status,monitorTrigger,field164,stable,field16,request; int16_t delay; };
	static void begin(State&s){s.first=1;s.stage=2;s.wait=2;}
	static void stop(State&s){s.first=0;s.stage=3;}
	static bool changed(uint32_t force,uint32_t other,uint32_t stage){return force || (other&&stage!=1);}
	template<class Backend>
	static bool process(State&s,Frame&f,Backend&b)
	{
		if(s.stage==1){
			if((s.gate|2u)==2){
				if(f.searchType==2){
					if(!b.invoke(Action::Stop,s,f))return false;
					f.status=4;return b.invoke(Action::Finish,s,f);
				}
				if(f.monitorTrigger){f.request=1;return b.invoke(Action::Begin,s,f)&&b.invoke(Action::Handoff,s,f);}
				if(s.gate==2&&!s.trigger&&f.field164){
					if(!b.invoke(Action::Monitor,s,f))return false;
					f.field164=0;return b.invoke(Action::Primary,s,f);
				}
			}
		}else if(s.stage==2)return b.invoke(Action::Continue,s,f);
		else if(s.stage==3&&((f.stable==1&&f.delay<1)||f.field16==1))
			return b.invoke(Action::Monitor,s,f)&&b.invoke(Action::Primary,s,f);
		return true;
	}
	struct OffsetState { std::array<int32_t,3> positions; };
	static int32_t offset(OffsetState&s,uint32_t first,uint16_t current,uint16_t adjustment,int32_t low,int32_t high)
	{
		if(first)s.positions.fill(-9999);
		int32_t p=std::bit_cast<int16_t>(uint16_t(current+adjustment));
		if(p<low)p=low;else if(p>high)p=high;
		s.positions={s.positions[1],s.positions[2],int32_t(std::bit_cast<int16_t>(uint16_t(p)))};
		uint32_t sum=uint32_t(s.positions[0])+uint32_t(s.positions[1])+uint32_t(s.positions[2]);
		int32_t average=std::bit_cast<int32_t>(sum)/3;
		return NativeFocusTransitions::wrappedDifference(average,int32_t(current));
	}
};
} // namespace libcamera::caihong

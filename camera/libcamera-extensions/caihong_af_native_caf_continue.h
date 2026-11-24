/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <cstdint>
namespace libcamera::caihong {
/* Original4BAD8 search continuation and4CE14 gate. Flag numbers retained where
 * upstream meaning is not established. Restart/finalize children are explicit.
 */
struct NativeCafContinue {
	enum class Action { Restart, Finalize };
	struct State { uint32_t status,counter,hillClimb,changeLatched,monitorValue;int32_t minimum,maximum;uint8_t monitorType; };
	struct Frame {
		uint32_t field740,field744,field748,field752,scene,field1284,field164,field44,mode,field1336,field12920;
		int32_t defaultPosition,target;
	};
	struct Configuration { uint32_t enabled;float multiplier;uint16_t monitorCount; };
	static bool gate(const State&s,const Configuration&c){return !(c.multiplier*float(c.monitorCount)>=float(s.monitorValue));}
	template<class Backend>
	static bool process(State&s,Frame&f,const Configuration&c,Backend&b)
	{
		bool selected=false;
		if(f.field740){
			selected=(f.field744&&s.monitorType==1&&!f.scene)||
			         (f.field748&&s.monitorType==2&&!f.scene)||
			         (f.field752&&s.monitorType==2&&f.scene==2);
		}
		if(f.field1284==1)s.counter=0;
		if(c.enabled&&gate(s,c)&&!f.field164&&s.hillClimb&&
		   (selected||!s.monitorType)&&(f.field44!=1||f.mode!=2)){
			++s.counter;
			if(s.counter>=4&&(!f.field1336||f.scene!=2))return b.invoke(Action::Restart,s,f);
		}else s.counter=0;
		if(s.status<2||s.status>4)return true;
		if(s.changeLatched&&!f.field12920)return b.invoke(Action::Restart,s,f);
		if(s.status==3){int32_t p=f.defaultPosition;f.target=p<s.minimum?s.minimum:p<=s.maximum?p:s.maximum;}
		return b.invoke(Action::Finalize,s,f);
	}
};
} // namespace libcamera::caihong

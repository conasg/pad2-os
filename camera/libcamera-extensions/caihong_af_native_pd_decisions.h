/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_pd_range.h"
namespace libcamera::caihong {
/* Original PD decision helpers89290/8CE38/89C80/89F0C/8AE20.
 * Calibration, thresholds and scene measurements remain caller inputs.
 */
struct NativePdDecisions {
	using Arithmetic=NativePdRange;
	static uint32_t quality(uint32_t confidence,uint32_t high,uint32_t low)
	{ return confidence>high?2u:confidence>=low?1u:0u; }
	static bool accept(uint32_t scene,uint32_t mode,uint32_t auxiliary,uint32_t manual,uint32_t trigger)
	{ return scene!=1||mode!=2||auxiliary||manual||trigger; }
	static int32_t clamp(int32_t value,int32_t low,int32_t high)
	{ return value>=high?high:value<=low?low:value; }
	static int32_t scaled(uint16_t current,int32_t defocus,uint32_t enabled,float scale,int32_t low,int32_t high)
	{
		int32_t target=enabled?Arithmetic::integer(std::fma(scale,float(defocus),float(current))):Arithmetic::add(defocus,current);
		return clamp(target,low,high);
	}
	struct StepState { uint32_t phase; };
	struct StepFrame { uint16_t current;int32_t defocus,step;uint32_t scene;float sceneThreshold; };
	template<class Backend>
	static std::optional<int32_t> stepped(StepState&s,const StepFrame&f,Backend&b)
	{
		int32_t target=Arithmetic::add(f.defocus,f.current);
		int32_t magnitude=std::bit_cast<int32_t>(NativeFocusTransitions::nativeMagnitude(f.defocus));
		auto times=[&](uint32_t n){return std::bit_cast<int32_t>(uint32_t(f.step)*n);};
		auto move=[&](uint32_t n,uint32_t phase){int32_t amount=times(n);if(f.defocus>0)amount=Arithmetic::sub(0,amount);target=Arithmetic::add(target,amount);s.phase=phase;};
		switch(s.phase){
		case 0:
			if(float(f.step)*6.0f>=float(magnitude)){
				if(float(f.step)*3.0f<float(magnitude))move(2,3);
				else if(float(f.step)*1.5f>=float(magnitude))s.phase=5;
				else move(1,4);
			}else {
				bool first=false;
				if(f.scene==2){auto measurement=b.measure();if(!measurement)return std::nullopt;first=*measurement>f.sceneThreshold&&double(magnitude)*0.5>double(times(8));}
				move(4,first?1:2);
			}break;
		case 1:
			if(magnitude>times(4)){move(4,2);break;}
			[[fallthrough]];
		case 2:
			if(magnitude>times(2)){move(2,3);break;}
			[[fallthrough]];
		case 3:
			if(magnitude>f.step)move(1,4);else s.phase=5;
			break;
		case 4:case 5:s.phase=5;break;
		default:target=0;break;
		}
		return clamp(target,b.minimum(),b.maximum());
	}
	/* Invoke the selected original history estimator before loading the live
	 * counter/tuning and target: that child is allowed to change them. */
	template<class Backend>
	static std::optional<bool> stabilize(Backend&b,int32_t tolerance)
	{
		auto position=b.estimate();if(!position)return std::nullopt;
		bool accepted=false;uint32_t count=b.count();
		if(count>=b.required()-1u){
			int32_t distance=std::bit_cast<int32_t>(NativeFocusTransitions::nativeMagnitude(Arithmetic::sub(*position,b.target())));
			if(distance<=tolerance){accepted=true;b.target(*position);}
		}
		b.count(count+1u);return accepted;
	}
};
} // namespace libcamera::caihong

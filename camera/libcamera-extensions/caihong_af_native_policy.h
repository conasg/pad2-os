/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_transitions.h"
#include <array>
namespace libcamera::caihong {
/* Original scalar policy leaves. Fields with unproven upstream semantics retain
 * native offset names; tuning comes from the selected OEM policy block.
 */
struct NativeFocusPolicy {
	struct State { uint32_t field0,field8,field12,counter16;int32_t counter20; };
	struct Frame {
		float field3536,field3616,field3528,field3540,field3568,field3524,field144;
		uint32_t scene,searchType,field13392,field13396,field184,monitorTrigger;
		uint64_t timing;
		int32_t compensation;
		uint8_t feature;
		uint16_t modeA,modeB;
	};
	struct Configuration {
		float field88,field92,field96,field100,field108,field112,field116,field120,field160,hc312;
		int32_t field164,field168;
		float field148,field152,field156;
		std::array<float,6> brightnessLevels;
	};
	static bool lt(float a,float b){return !(a>=b);}
	static bool le(float a,float b){return !(a>b);}
	static bool alternate(State&s,const Frame&f,const Configuration&c)
	{
		bool value=f.field3540>=((s.field0?-0.5f:0.5f)+float(c.field164));s.field0=value;return value;
	}
	static bool rule(State&s,const Frame&f,const Configuration&c)
	{
		float ratio=f.field3536==0?f.field3536:f.field3616/f.field3536;
		float threshold=s.field8?c.field92+c.field88:c.field88-c.field92;
		s.field8=lt(ratio,threshold)&&f.scene==1;
		if(lt(f.field3528,float(c.field168))){
			float base=std::fma(f.field3540,5.0f,c.field96);
			float edge=s.field12?base+c.field100:base-c.field100;
			s.field12=lt(f.field3528,edge);
		}
		if(le(ratio,0)||le(f.field3528,0))return false;
		bool result=s.field8&&s.field12;
		if(result)s.counter16=0;else ++s.counter16;
		return result;
	}
	static bool searchGate(const Frame&f,const Configuration&c)
	{
		if(f.searchType)return false;
		if(le(f.field3528,c.field112)||f.field3536>=c.field116||le(f.field144,c.field120))
			return !le(f.field3528,c.field108);
		return true;
	}
	static bool veto(const Frame&f,const Configuration&c)
	{
		return f.feature==3&&((f.modeA&0xfffe)==0x40||f.modeB==4)&&
		       le(f.field3568,c.hc312)&&lt(f.field3524,c.field160);
	}
	static void brightnessLevel(Frame&f,const Configuration&c)
	{
		f.compensation=7;
		for(unsigned i=0;i<6;++i)if(le(f.field3568,c.brightnessLevels[i])){f.compensation=int32_t(i+1);break;}
	}
	static bool gateA(Frame&f,const Configuration&c)
	{
		int32_t upper=NativeFocusTransitions::nativeFloatToInt(c.field148);
		int32_t lower=NativeFocusTransitions::nativeFloatToInt(c.field156);
		brightnessLevel(f,c);
		float threshold=f.compensation==7?-1.0f:c.field152;
		bool result=f.compensation>upper && !(f.field3524>=threshold);
		if(f.compensation<lower&&lt(f.field3524,c.field160))result=true;
		return result;
	}

	static bool scene(const Frame&f)
	{
		if(f.field13392||f.field13396)return false;
		if(f.field184)return true;
		return f.monitorTrigger&&f.timing<0x6acfc0;
	}
};
} // namespace libcamera::caihong

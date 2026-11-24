/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <bit>
#include <cstdint>
namespace libcamera::caihong {
/* Native81588/B3AB4/B2D34. Raw field names retain unproven input semantics.
 * B3AB4's signed bounds and unordered float branches follow the instructions.
 */
struct NativePrimaryFocusPolicy {
	struct State {
		std::array<uint32_t,4> result,flags,childA,childB;
		uint32_t kind,field1372,counter1828;
	};
	struct Frame {
		uint32_t field164,field1384,field176,field1264,field1392,field188,field192;
		int32_t field2696;
		float metric144,threshold1268;
		uint32_t valid1289628,field600;
		uint8_t field48,field49,field50,field1388,field1389,feature12612,mode80,selected1402;
		uint32_t field436,field440,field196,field252,scene3656,mode68,field40,field36,field668;
	};
	struct Configuration {
		uint32_t featureEnabled,common28,common32,common40,common44,common56,haf24,haf44;
		float common36,common48,common52;
		int32_t bound16,bound24;
	};
	static bool le(float a,float b){return !(a>b);}
	static bool gate(const Frame&f,const Configuration&c)
	{
		uint32_t flag=f.field436?(f.field440&1):0;
		if(!c.haf24||(!f.field196&&!(f.field252|flag)))return false;
		bool result=false;
		if(c.common28==1&&c.haf44==1&&f.scene3656==2)
			result=!c.common32||le(f.metric144,c.common36);
		if(c.common40==1&&f.scene3656==3&&(le(f.metric144,c.common48)||!c.common44))result=true;
		if(c.haf44==1&&!f.scene3656&&(!c.common56||le(f.metric144,c.common52))&&
		   (f.mode68!=2||(!f.field40&&(!f.field36||f.field668))))return true;
		return result;
	}
	static bool priority(State&s,Frame&f,const Configuration&c)
	{
		uint32_t previous192=f.field192,previous188=f.field188;
		if(s.field1372)s.counter1828=0;
		else {uint32_t before=s.counter1828++;if(std::bit_cast<int32_t>(before)>=5)return true;}
		uint32_t total=f.field48>=2?f.field48:1;
		if(f.field600){
			int32_t width=int32_t(f.field49)-2*int32_t(f.field1388);
			int32_t height=int32_t(f.field50)-2*int32_t(f.field1389);
			total=uint32_t(width)*uint32_t(height)+1;
		}
		// Native computes double division, then rounds to float before FCMP.
		float ratio=float(double(f.valid1289628)/double(total));
		if(gate(f,c)&&!(ratio>=0.5f)&&!f.feature12612&&f.field2696<=c.bound16&&
		   f.field2696>=11&&!previous192){f.field1392=0;return true;}
		f.field1392=1;
		if(previous188)return true;
		return s.flags[2]==1&&f.mode80==1&&!f.feature12612&&s.flags[1]==1&&
		       f.field2696<=c.bound24&&!previous192;
	}
	static void mix(State&s,Frame&f,const Configuration&c)
	{
		s.flags={};
		if(s.childA[3]&&!f.field164&&(f.mode80==0||f.mode80==2))s.flags[0]=1;
		if(s.childB[3])s.flags[1]=1;
		if(f.mode80==1&&!f.field164)s.flags[2]=1;
		bool selected=false;
		if(f.field1384&&c.featureEnabled&&priority(s,f,c)){
			selected=true;s.childB[3]=1;s.flags[1]=1;
			s.result={s.childB[0],s.childB[1],s.childB[2],1};s.kind=2;
		}else{
			s.result=s.childA;s.kind=s.flags[0]?1:s.flags[2]?3:1;
		}
		if((f.field176==1||f.field2696>=3800)&&f.metric144>=f.threshold1268&&f.field1264){
			s.childB[3]=0;s.flags[1]=0;s.result=s.childA;s.kind=1;f.field1392=0;
		}
		f.selected1402=uint8_t(selected);
	}
};
} // namespace libcamera::caihong

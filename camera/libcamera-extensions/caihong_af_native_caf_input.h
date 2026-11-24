/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <cstdint>
#include <optional>
#include <utility>
namespace libcamera::caihong {
/* Original SetCAFInput47830. Bit fields preserve original float representations;
 * addresses are caller-owned tokens, never dereferenced by this component.
 */
struct NativeCafInput {
	struct State {
		uint64_t frame;
		uint32_t firstRun,input8,alternate,field20;
		int32_t position,previousTarget;
		uintptr_t statistics;
		uint32_t scene,exposureBits,field48,field52,valueBits,brightnessBits,compensation;
		int32_t minimum,maximum,defaultPosition,step,rangeLow,rangeHigh;
		uint32_t fineMode,type;
		uintptr_t hillClimbTuning,fineTuning,auxiliaryTuning;
	};
	struct Frame {
		uint64_t frame;
		uint16_t currentPosition;
		uintptr_t statistics,hillClimbTuning,fineTuning,auxiliaryTuning;
		uint32_t input8,alternate,scene,exposureBits,field48,field52,valueBits,brightnessBits,compensation,field20,fineMode;
		int32_t minimum,maximum,defaultPosition,step,rangeLow,rangeHigh;
		float sceneMetric;
		uint32_t cropRangeEnabled,field1112,field216;
		int32_t field1116,field1120;
	};
	struct Configuration { int32_t sceneMinimum,sceneMaximum,sceneThreshold,alternateMinimum,alternateMaximum; };
	template<class Backend>
	static bool prepare(State&s,const Frame&f,const Configuration&c,uint32_t type,Backend&b)
	{
		if(type==2){s.rangeLow=s.rangeHigh=s.step=0;}
		else if(type==1){s.rangeLow=f.rangeLow;s.rangeHigh=f.rangeHigh;s.step=f.step;}
		s.position=s.firstRun==1?int32_t(f.currentPosition):s.previousTarget;s.type=type;s.frame=f.frame;
		s.brightnessBits=f.brightnessBits;s.statistics=f.statistics;s.compensation=f.compensation;
		s.valueBits=f.valueBits;s.input8=f.input8;s.alternate=f.alternate;s.scene=f.scene;
		s.exposureBits=f.exposureBits;s.fineMode=f.fineMode;s.field48=f.field48;s.field52=f.field52;s.field20=f.field20;
		if(type==2&&s.scene==1){
			if(!(f.sceneMetric>float(c.sceneThreshold))){s.minimum=f.minimum;s.maximum=f.maximum;}
			else{s.minimum=c.sceneMinimum;s.maximum=c.sceneMaximum;}
			if(f.cropRangeEnabled){auto range=b.range(s,f);if(!range)return false;s.minimum=range->first;s.maximum=range->second;}
		}else if(type==2&&f.input8){s.minimum=c.alternateMinimum;s.maximum=c.alternateMaximum;}
		else{s.minimum=f.minimum;s.maximum=f.maximum;}
		if(type==2&&s.scene==2&&f.field1112&&!f.field216){s.minimum=f.field1116;s.maximum=f.field1120;}
		// Native always overwrites the temporary cropped midpoint at76.
		s.defaultPosition=f.defaultPosition;s.hillClimbTuning=f.hillClimbTuning;
		s.fineTuning=f.fineTuning;s.auxiliaryTuning=f.auxiliaryTuning;return true;
	}
};
} // namespace libcamera::caihong

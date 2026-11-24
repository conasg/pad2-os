/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <bit>
#include <cstdint>
#include <optional>
namespace libcamera::caihong {
/* Original HAF Process62CD4. Platform property parsing is supplied as an
 * integer input; absent Android override property means zero. Raw statistics,
 * monitor/predicate/reset/search operations remain explicit child dependencies.
 */
struct NativeHafProcess {
	enum class Action { Prepare, Manual, Rule, Common, Metric, Alternate, Primary, Veto,
	                    Scene, Inputs, Update, ResetMonitor, ResetSearch, ResetCommon,
	                    ReturnMonitor, Special, Monitor, Preprocess, Search, Post };
	struct State { uint32_t field5908,field5916; };
	struct Frame {
		int16_t delay;
		uint16_t wait;
		uint32_t overrideMask;
		uint8_t featureIndex,frame80;
		int32_t overridePosition,minimum,maximum,target;
		uint16_t current;
		uint32_t publicStatus,field2808,mode,field3620,field44,alternate;
		uint32_t metricBits;
		float sceneMetric;
		int32_t primaryThreshold;
		uint32_t primary,veto,field1152,field1412,source22600,scene,field184;
		uint32_t field224,field32,field164,field3608,field24,field3612,field28;
		float exposure;
		uint32_t tuningA24,tuningB24,field1372,field13264;
		float field3224;
		uint32_t field196;
	};
	template<class Backend>
	static bool reset(State&s,Frame&f,Backend&b,bool clearFlag)
	{
		if(!b.invoke(Action::ResetMonitor,s,f,0)||!b.invoke(Action::ResetSearch,s,f,0)||
		   !b.invoke(Action::ResetCommon,s,f,0))return false;
		f.field164=0;
		if(clearFlag)f.field32=0;
		else if(!b.invoke(Action::ReturnMonitor,s,f,0))return false;
		return true;
	}
	template<class Backend>
	static int32_t process(State&s,Frame&f,Backend&b)
	{
		if(f.delay>0)--f.delay;
		if(f.wait){--f.wait;return 0;}
		if((f.overrideMask>>(f.featureIndex&31))&1u){
			int32_t p=f.overridePosition;
			if(p>f.maximum||p<f.minimum)return 1;
			if(!b.invoke(Action::Prepare,s,f,0))return -1;
			f.target=p;f.current=uint16_t(p);return 0;
		}
		if(s.field5908)f.publicStatus=0;
		if(f.field2808==1){++f.frame80;return 1;}
		if(f.mode==5)return b.invoke(Action::Manual,s,f,0)?0:-1;
		auto v=b.invoke(Action::Rule,s,f,0);if(!v)return -1;f.field44=*v!=0||f.field3620!=0;
		auto common=b.invoke(Action::Common,s,f,0);if(!common)return -1;
		v=b.invoke(Action::Metric,s,f,*common);if(!v)return -1;f.metricBits=uint32_t(*v);
		v=b.invoke(Action::Alternate,s,f,0);if(!v)return -1;f.alternate=uint32_t(*v);
		f.primary=0;
		if(f.sceneMetric<float(f.primaryThreshold)&&f.sceneMetric>0){v=b.invoke(Action::Primary,s,f,0);if(!v)return -1;f.primary=uint32_t(*v);}
		v=b.invoke(Action::Veto,s,f,0);if(!v)return -1;f.veto=uint32_t(*v);
		if(f.field1152)f.field1412=f.source22600;
		if(f.scene==2){v=b.invoke(Action::Scene,s,f,0);if(!v)return -1;f.field184=uint32_t(*v);}
		if(!b.invoke(Action::Inputs,s,f,0)||!b.invoke(Action::Update,s,f,0))return -1;
		if(f.field224&&!reset(s,f,b,false))return -1;
		if(f.field32&&!reset(s,f,b,true))return -1;
		if(!f.field3608&&!f.field24&&!f.field3612&&f.field28&&
		   (f.exposure==100.0f||!s.field5908||f.tuningA24||f.tuningB24)){
			if(!b.invoke(Action::Prepare,s,f,0))return -1;
			if(f.field1372){if(!b.invoke(Action::Special,s,f,0))return -1;}
			else if(!f.field13264||f.field3224>=0.2f||!f.field196){
				if(!b.invoke(Action::Monitor,s,f,0)||!b.invoke(Action::Preprocess,s,f,0))return -1;
				if(!s.field5916&&(!b.invoke(Action::Search,s,f,0)||!b.invoke(Action::Post,s,f,0)))return -1;
			}
		}
		return 0;
	}
};
} // namespace libcamera::caihong

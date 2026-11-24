/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cstdint>
#include <optional>
namespace libcamera::caihong {
/* Original outer search dispatcher4D050. Policy predicates, primary monitor,
 * phase controller, history queues and lens trajectory generation are explicit
 * children; this component preserves their ordering and publication semantics.
 */
struct NativeCafDispatch {
	enum class Action { Monitor, GateA, GateB, Field188, Field192, Field1396, Veto, Range,
	                    Stop, Finish, ResetMonitor, History, Handoff, Record,
	                    Primary, Control, Trajectory, Notify };
	struct Monitor { uintptr_t address;std::array<uint32_t,4> words;uint8_t byte16,byte17;int32_t field20; };
	struct State {
		uint32_t resultStatus,stage,subtype,previousStatus;
		uint8_t trigger;
		uintptr_t monitorAddress;
		std::array<uint32_t,4> monitorWords;
		uint8_t monitorByte16,monitorByte17;
		int32_t monitorField20,current;
		uint16_t scanFrame;
	};
	struct Frame {
		uint8_t moveCount;
		uint32_t monitorTrigger,monitorMode,gate176,field188,field192,field1396,veto,primary,scene;
		uint32_t feature1352,flag1412;
		uint16_t scanLimit,current;
		int32_t target,maximum,defaultPosition;
		uint32_t searchType,status,publishedStage,publishedSubtype;
	};
	static void publishPosition(Frame&f){int32_t p=f.target>=f.maximum?f.maximum:f.target;f.current=p<0?0:uint16_t(p);}
	template<class Backend>
	static bool process(State&s,Frame&f,uint32_t primaryGate,Backend&b)
	{
		f.moveCount=0;s.trigger=uint8_t(f.monitorTrigger);
		auto monitor=b.monitor(s,f);if(!monitor)return false;
		s.monitorAddress=monitor->address;s.monitorWords=monitor->words;
		s.monitorByte16=monitor->byte16;s.monitorByte17=monitor->byte17;
		f.monitorMode=s.resultStatus==1;s.monitorField20=monitor->field20;s.current=f.current;
		auto gate=b.invoke(Action::GateA,s,f);if(!gate)return false;
		if(!*gate){gate=b.invoke(Action::GateB,s,f);if(!gate)return false;}
		f.gate176=*gate!=0;
		auto v=b.invoke(Action::Field188,s,f);if(!v)return false;f.field188=uint32_t(*v);
		v=b.invoke(Action::Field192,s,f);if(!v)return false;f.field192=uint32_t(*v);
		v=b.invoke(Action::Field1396,s,f);if(!v)return false;f.field1396=uint32_t(*v);
		v=b.invoke(Action::Veto,s,f);if(!v)return false;f.veto=uint32_t(*v);
		if(((!f.primary||!primaryGate)&&!f.veto)||f.scene==1){
			if(f.feature1352&&f.flag1412&&f.scene==1){
				uint16_t frame=s.scanFrame,limit=f.scanLimit;
				if(frame<limit){
					v=b.invoke(Action::Range,s,f);if(!v)return false;f.target=uint16_t(*v);f.searchType=2;
					if(!b.invoke(Action::Stop,s,f)||!b.invoke(Action::Finish,s,f))return false;
					publishPosition(f);++s.scanFrame;return true;
				}
				if(frame==limit){if(!b.invoke(Action::ResetMonitor,s,f))return false;++s.scanFrame;}
			}else s.scanFrame=0;
			if(!b.invoke(Action::History,s,f))return false;
			bool cancelled=false;
			if(s.stage==3){if(!b.invoke(Action::Finish,s,f))return false;}
			else if(s.stage==2){v=b.invoke(Action::Handoff,s,f);if(!v)return false;cancelled=*v!=0;}
			else if(s.stage==1){if(!b.invoke(Action::Primary,s,f))return false;}
			if(!cancelled&&!b.invoke(Action::Control,s,f))return false;
			if(!b.invoke(Action::Record,s,f))return false;
			if(s.stage==1&&!b.invoke(Action::Trajectory,s,f))return false;
			publishPosition(f);
			if(!b.invoke(Action::Notify,s,f))return false;
			f.publishedStage=s.stage;f.publishedSubtype=s.subtype;s.previousStatus=f.status;return true;
		}
		if(!b.invoke(Action::Stop,s,f))return false;
		f.target=f.defaultPosition;f.searchType=2;
		if(!b.invoke(Action::Finish,s,f))return false;
		publishPosition(f);return true;
	}
};
} // namespace libcamera::caihong

/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <cstdint>
#include <optional>
namespace libcamera::caihong {
/* Original ProcessCafSearchStats4860C, including the exposure rebase request.
 * Search invocation/input conversion and secondary gates are explicit children.
 */
struct NativeCafHandoff {
	enum class Action { Restart, Stop, Changed, Offset, Prepare, Search, Cancel };
	struct State {
		uint32_t hillClimb,fine,wait,rebaseInitialized,changeLatched;
		int32_t offset,resultTarget,subtype;
		uint32_t cancelOutput;
	};
	struct Frame {
		uint32_t field232,searchType,field1016,scene,field13372;
		float field3524,field1020,field3528;
		uint16_t current;
		int32_t defaultPosition,field2696,field1024,field1028,target;
		uint32_t rebaseRequested;
		int32_t publishedOffset;
	};
	template<class Backend>
	static bool process(State&s,Frame&f,Backend&b)
	{
		if(f.field232)return b.invoke(Action::Restart,s,f,0).has_value();
		s.hillClimb=f.searchType==0;s.fine=f.searchType==1;
		if(f.field1016 && uint32_t(f.scene-1u)>=2 && !f.field13372 &&
		   !(f.field3524>=0) && f.field1020>f.field3528){
			bool hold=false;
			if(f.defaultPosition<=int32_t(f.current)&&f.field2696>=3800)hold=true;
			else if(f.field1024<=int32_t(f.current)){
				if(f.field2696>=3800){s.hillClimb=s.fine=0;f.target=f.defaultPosition;
					if(!b.invoke(Action::Stop,s,f,0))return false;}
			}else if(f.field2696>=3800&&f.field1028<=int32_t(f.current))hold=true;
			if(hold){s.hillClimb=s.fine=0;f.target=f.current;if(!b.invoke(Action::Stop,s,f,0))return false;}
		}
		if(s.wait){--s.wait;return true;}
		if(!s.changeLatched){auto changed=b.invoke(Action::Changed,s,f,0);if(!changed)return false;s.changeLatched=uint32_t(*changed);}
		if(!s.rebaseInitialized){f.rebaseRequested=1;s.rebaseInitialized=1;s.changeLatched=0;}
		if(s.fine){
			auto offset=b.invoke(Action::Offset,s,f,0);if(!offset)return false;s.offset=*offset;
			if(!b.invoke(Action::Prepare,s,f,1)||!b.invoke(Action::Search,s,f,0))return false;
			f.target=s.resultTarget;f.publishedOffset=s.offset;s.subtype=4;return true;
		}
		if(s.hillClimb){
			if(!b.invoke(Action::Prepare,s,f,2)||!b.invoke(Action::Search,s,f,0))return false;
			f.target=s.resultTarget;s.subtype=3;auto cancelled=b.invoke(Action::Cancel,s,f,0);
			if(!cancelled)return false;
			if(*cancelled)s.cancelOutput=1;
		}
		return true;
	}
};
} // namespace libcamera::caihong

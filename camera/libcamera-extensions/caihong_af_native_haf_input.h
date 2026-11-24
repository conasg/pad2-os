/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_pd_range.h"
#include <algorithm>
namespace libcamera::caihong {
/* Original HAF control/input/preprocess rules. Backend operations preserve
 * native reset/getter/virtual-method dependencies until those are connected. */
struct NativeHafInput {
	using Rectangle=std::array<uint32_t,4>;
	struct State {Rectangle region,previousRegion;uint32_t first,skip,previousType,metricMode,savedTarget,searchCounter,stage;};
	struct Frame {
		uint32_t mode,previousMode,request,trigger,enabled,publicStatus,previousPosition,defaultPosition,disabled,flag196,notify,flag212,status;
		uint8_t command;int8_t pending;uint16_t current;uint32_t target;
		std::array<uint16_t,127>positions;
		uint32_t selectEnabled,overlayEnabled,selectReset,regionEnabled,selectedFlag,overlayFlag,overlayKind;
		uint32_t previousSelection,selection;
		Rectangle requestedRegion,overlayRegion,selectedRegion;uint32_t selectedMetadata;bool selected,invalidSelection;
	};
	struct Descriptor {uint32_t type,enabled;Rectangle region;uint32_t metadata;};
	struct Snapshot {State state;Frame frame;Descriptor descriptor;};
	static int32_t signed16(uint32_t n){return int32_t(std::bit_cast<int16_t>(uint16_t(n)));}
	static float overlap(const Rectangle&a,const Rectangle&b)
	{
		if(a==b)return 1.0f;
		uint32_t x=std::max(a[0],b[0]),y=std::max(a[1],b[1]);
		uint32_t ax=a[0]+a[2],bx=b[0]+b[2],ay=a[1]+a[3],by=b[1]+b[3];
		uint32_t right=std::min(ax,bx),bottom=std::min(ay,by);
		if(signed16(right)<=signed16(x)||signed16(bottom)<=signed16(y))return 0;
		int32_t intersection=signed16(right-x)*signed16(bottom-y);
		int32_t bounding=signed16(std::max(ax,bx)-std::min(a[0],b[0]))*signed16(std::max(ay,by)-std::min(a[1],b[1]));
		return float(intersection)/float(bounding);
	}
	template<class Backend>static std::optional<uint64_t> start(Snapshot&s,Backend&b)
	{
		s.frame.trigger=0;
		if(s.frame.enabled){if(s.frame.publicStatus==1)s.frame.request=1;return b.owner();}
		s.frame.enabled=1;
		for(int action:{0,1,2})if(!b.invoke(action,s))return std::nullopt;
		s.frame.disabled=0;s.frame.status=0;
		return b.invoke(3,s);
	}
	template<class Backend>static std::optional<uint64_t> modeReset(Snapshot&s,Backend&b)
	{
		uint32_t mode=s.frame.mode;s.frame.enabled=0;
		if(mode==1||mode==2)return b.invoke(5,s);
		return b.owner();
	}
	template<class Backend>static bool updateMode(Snapshot&s,Backend&b)
	{
		uint32_t mode=s.frame.mode;
		if(mode!=UINT32_MAX&&mode!=s.frame.previousMode){if(mode==3){s.frame.current=uint16_t(s.frame.target=s.frame.defaultPosition);}if(!b.invoke(4,s))return false;}
		s.frame.previousMode=mode;return true;
	}
	template<class Backend>static bool updateRequest(Snapshot&s,uint32_t managerFlag,Backend&b)
	{
		uint32_t mode=s.frame.mode;
		bool stop=false,clear=false;
		if(s.frame.flag196&&(s.frame.command&0xfdu)==1){
			if(managerFlag){if(!b.invoke(5,s))return false;clear=true;}
			else if(s.state.stage-3u>=2u)clear=true;else stop=true;
		}else switch(s.frame.command){
		case 0: {
			if(!b.invoke(5,s))return false;
			return true;
		}
		case 1:stop=true;break;
		case 2:clear=true;break;
		case 3:if(s.frame.flag212!=1&&s.frame.trigger!=1)s.frame.trigger=1;return true;
		default:return true;
		}
		if(clear){s.frame.trigger=0;return true;}
		if(stop){
			s.frame.trigger=0;
			if(s.frame.enabled){
				if(s.frame.publicStatus==1){
					if(!b.invoke(6,s)||!b.invoke(0,s))return false;
					s.frame.request=0;if(mode-1u>=2u)s.frame.enabled=0;
					s.frame.previousPosition=s.frame.current;s.state.metricMode=0;
				}else if(mode-1u>=2u)s.frame.enabled=0;
			}
		}return true;
	}
	template<class Backend>static bool selectRegion(Snapshot&s,Backend&b)
	{
		if(s.frame.invalidSelection)return false;
		if(s.frame.selected){s.descriptor.region=s.frame.selectedRegion;s.descriptor.metadata=s.frame.selectedMetadata;s.frame.selection=1;}
		else if(!s.frame.regionEnabled||s.descriptor.type==2){s.frame.previousSelection=s.frame.selection=0;}
		else {
			s.descriptor.type=1;s.descriptor.enabled=1;s.descriptor.region=s.frame.requestedRegion;s.descriptor.metadata=0;
			if(s.frame.status==1&&s.frame.selectEnabled&&s.frame.selectReset&&!s.frame.previousSelection)if(!b.invoke(3,s))return false;
			s.frame.previousSelection=1;
		}
		if(s.frame.overlayEnabled&&s.frame.overlayFlag&&s.frame.overlayKind==9){s.descriptor.type=1;s.descriptor.enabled=1;s.descriptor.region=s.frame.overlayRegion;s.descriptor.metadata=0;}
		return true;
	}
	template<class Backend>static std::optional<uint64_t> regionReset(Snapshot&s,Backend&b)
	{
		uint64_t result=b.descriptor();
		if((s.descriptor.type==2||s.state.previousType==2)&&(s.descriptor.type!=s.state.previousType||s.state.region!=s.state.previousRegion)){
			for(int action:{0,1,2}){auto value=b.invoke(action,s);if(!value)return std::nullopt;result=*value;}
			s.frame.disabled=0;if((s.descriptor.type&~1u)==2)return b.invoke(3,s);
		}return result;
	}
	template<class Backend>static bool preprocess(Snapshot&s,Backend&b)
	{
		s.state.savedTarget=s.frame.target;
		if(!b.invoke(7,s))return false;
		switch(s.descriptor.type){case 1:s.state.region=s.descriptor.region;break;case 2:s.state.region=b.type2Region();break;case 3:s.state.region=b.type3Region();break;default:s.state.region={};}
		int8_t count=0;
		if(s.state.first)s.state.previousRegion=s.state.region;
		else if(s.state.previousType==s.descriptor.type)count=std::max(s.frame.pending,int8_t(!(overlap(s.state.region,s.state.previousRegion)>=0.25f)));
		s.state.skip=0;if(s.frame.disabled)count=0;
		if(count>=1){if(s.frame.pending){s.frame.target=s.frame.positions[size_t(count-1)];s.frame.current=uint16_t(s.frame.target);}s.frame.pending=int8_t(count-1);s.state.skip=1;}
		if(!b.invoke(8,s))return false;
		s.state.previousType=s.descriptor.type;s.state.previousRegion=s.state.region;return true;
	}
};
} // namespace libcamera::caihong

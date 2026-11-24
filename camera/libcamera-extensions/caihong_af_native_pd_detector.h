/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_pd_decisions.h"
namespace libcamera::caihong {
/* Native8D078 selected PD detector parent. Child measurements are explicit;
 * none of the calibration, threshold, exposure or mode inputs is invented. */
struct NativePdDetector {
	using A=NativePdRange;
	struct State {
		uint32_t latch,force,target,rawTarget,kind,status,selector,word64;
		int32_t defocus;
		uint32_t invalidCount,stable,quality,holdCount,historyCount;
		uint8_t stableOutput;
	};
	struct Frame {
		bool inputsValid;
		uint32_t mode,scene,param172,aux72,manual,monitorFlags;
		uint32_t roiWidth,roiHeight,sensorWidth,sensorHeight,flag1284;
		float ratioLow,ratioHigh;int32_t field2696;
		float scale256,scale260,exposure,historyDeviation;
		uint16_t current,smallMove;
		uint32_t failureLimit,historyRequired,historyEnabled,rankEnabled,rank;
		int32_t minimum,maximum;
		uint32_t field1240,holdEnabled,disable164,disable192,acceptSamples;
	};
	static uint32_t unsignedFloat(float n){if(std::isnan(n)||n<=0)return 0;if(n>=4294967296.0f)return UINT32_MAX;return uint32_t(n);}
	static int32_t integer(double n){if(std::isnan(n))return 0;if(n>=2147483648.0)return INT32_MAX;if(n<=-2147483648.0)return INT32_MIN;return int32_t(n);}
	template<class Backend>
	static std::optional<uint32_t> detect(State&s,Frame&f,Backend&b)
	{
		if(!f.inputsValid)return 1;
		const uint32_t current=f.current,historyRequired=f.historyRequired;
		uint32_t failureLimit=f.failureLimit;
		const float scale256=f.scale256,scale260=f.scale260,deviationLimit=f.historyDeviation;
		float rw=float(f.roiWidth),rh=float(f.roiHeight),sw=float(f.sensorWidth),sh=float(f.sensorHeight);
		float ratio=std::sqrt(rw*rw+rh*rh)/std::sqrt(sw*sw+sh*sh);
		/* B.GT excludes ordered-greater only; B.GE rejects unordered below. */
		if(!(ratio>f.ratioHigh)&&f.field2696>=3800&&f.scene==1&&f.flag1284){failureLimit=0;s.latch=1;}
		uint32_t latch=0;
		if(f.scene==1){latch=s.latch;if(latch==1&&ratio>=f.ratioLow){latch=0;s.latch=0;}}
		else s.latch=0;
		int32_t target=int32_t(current);uint32_t rawTarget=0,converged=0;
		if((f.monitorFlags&0x80000000u)||latch==1){
			++s.invalidCount;
			if(s.invalidCount>failureLimit&&s.stable&&f.exposure==100.0f){rawTarget=current;s.status=2;s.invalidCount=0;}
			else {target=int32_t(current);s.status=1;rawTarget=uint32_t(s.defocus)+current;s.quality=0;}
		}else {
			if((f.maximum==int32_t(f.current)&&s.defocus>0)||(f.minimum==int32_t(f.current)&&s.defocus<0)){s.word64=0;s.defocus=0;}
			s.invalidCount=0;
			if(!b.quality(s,f))return std::nullopt;
			auto position=b.position(s,f,f.mode==2||f.param172==1||f.aux72);if(!position)return std::nullopt;target=*position;
			if(f.historyEnabled&&f.scene==1){
				auto count=b.count(s,f);if(!count)return std::nullopt;
				if(*count>=historyRequired){
					auto deviation=b.deviation(s,f,historyRequired);if(!deviation)return std::nullopt;
					if(*deviation>deviationLimit||!(f.exposure>=100.0f)){
						auto median=b.median(s,f,historyRequired);if(!median)return std::nullopt;int32_t value=A::integer(*median);
						if(f.rankEnabled){auto ranked=b.rank(s,f,historyRequired,f.rank);if(!ranked)return std::nullopt;value=A::integer(*ranked);}
						value=NativePdDecisions::clamp(value,f.minimum,f.maximum);
						target=integer(std::fma(double(A::sub(value,int32_t(current))),0.3,double(current)));
					}
				}
			}
			rawTarget=uint32_t(s.defocus)+current;
			if(f.scene==1&&f.mode==2&&target!=int32_t(current)&&uint32_t(NativeFocusTransitions::nativeMagnitude(A::sub(target,int32_t(current))))<=f.smallMove)target=int32_t(current);
			auto threshold=b.threshold(s,f);if(!threshold)return std::nullopt;
			uint32_t magnitude=uint32_t(NativeFocusTransitions::nativeMagnitude(s.defocus));
			uint32_t limit=f.field1240?*threshold:*threshold+15u;
			uint32_t quality=s.quality;
			if(f.holdEnabled&&quality==1){
				bool hold=true;if(magnitude<=*threshold)s.holdCount=0;else {++s.holdCount;hold=s.holdCount<=2;}
				if(hold)target=int32_t(current);
			}
			if(quality==2||s.force==1){
				if(s.historyCount<f.acceptSamples-1u&&magnitude<=*threshold)target=int32_t(current);
				uint32_t boundary=unsignedFloat(std::fma(scale260*scale256,float(limit),0.5f));
				if(magnitude>=boundary){converged=0;s.historyCount=0;}
				else {auto accepted=b.stabilize(s,f,target,*threshold);if(!accepted)return std::nullopt;converged=*accepted;}
			}else if(quality==1){converged=magnitude<=*threshold;if(f.manual&&converged)target=int32_t(current);}
			if(s.stable&&f.exposure==100.0f&&s.status!=4&&converged){auto accepted=b.accept(s,f);if(!accepted)return std::nullopt;if(*accepted){s.status=0;return publish(s,current,target,rawTarget);}}
			s.status=1;
		}
		if(f.disable164&&!converged&&!f.disable192){s.quality=0;s.status=2;}
		return publish(s,current,target,rawTarget);
	}
	static uint32_t publish(State&s,uint32_t current,int32_t target,uint32_t rawTarget)
	{
		if(s.status-2u<2u){s.target=current;s.kind=0;}
		else if(s.status<=1){s.target=uint32_t(target);s.kind=s.quality;}
		s.stableOutput=uint8_t(s.stable);s.selector=1;s.rawTarget=rawTarget;return 0;
	}
};
} // namespace libcamera::caihong

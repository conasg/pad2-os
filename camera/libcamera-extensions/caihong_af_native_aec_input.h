/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
namespace libcamera::caihong {
/* Original libAF SetPara(case12), 2c120 -> 2c8bc -> 2d888.
 * The 96-byte AEC payload is copied to shared context+3528. Names are recovered
 * from the original diagnostic at12607 and its argument loads, not inferred
 * from sample values. Tokens/padding remain opaque and are never dereferenced.
 *
 * In the older CAF/HAF typed ports, exposureBits/exposure are historical names
 * for +20 convergencePercent, NOT +56 exposureTime. The distinction matters:
 * HAF's ==100.0f gate tests convergence, not exposure duration.
 */
struct NativeAecInput {
	struct Payload {
		std::array<uint8_t,96> bytes{};
		uint32_t word(size_t off) const {
			return uint32_t(bytes[off]) | uint32_t(bytes[off+1])<<8 |
			       uint32_t(bytes[off+2])<<16 | uint32_t(bytes[off+3])<<24;
		}
		void setWord(size_t off,uint32_t v) {
			for(size_t i=0;i<4;++i)bytes[off+i]=uint8_t(v>>(8*i));
		}
		uint64_t wide(size_t off) const {return uint64_t(word(off)) | uint64_t(word(off+4))<<32;}
		float scalar(size_t off) const {return std::bit_cast<float>(word(off));}
		float luxIndex() const {return scalar(0);}
		int32_t exposureIndex() const {return std::bit_cast<int32_t>(word(4));}
		float currentLuma() const {return scalar(8);}
		float currentGain() const {return scalar(12);}
		int8_t currentFPS() const {return std::bit_cast<int8_t>(bytes[16]);}
		float convergencePercent() const {return scalar(20);}
		uint32_t lumaValuesCount() const {return word(24);}
		uint64_t lumaValuesToken() const {return wide(32);}
		float brightnessValue() const {return scalar(40);}
		float apertureValue() const {return scalar(44);}
		float sensitivityValue() const {return scalar(48);}
		uint64_t exposureTime() const {return wide(56);}
		float exposureValue() const {return scalar(64);}
		uint32_t pixelsPerRegion() const {return word(68);}
		uint32_t ledAssisted() const {return word(72);}
		uint32_t preflashDerivedFlag() const {return word(80);}
		uint32_t preflashState() const {return word(84);}
		float faceLuma() const {return scalar(88);}
		uint32_t backlitFace() const {return word(92);}
	};
	static bool decode(std::span<const uint8_t> input,Payload &out) {
		if(input.size()!=out.bytes.size())return false;
		Payload p;
		for(size_t i=0;i<p.bytes.size();++i)p.bytes[i]=input[i];
		out=p;return true;
	}
	struct State {
		uint32_t ledLatch; // context+212, preserve original integer semantics
		int16_t field326;
		uint32_t field28,field88,field32;
		Payload shared;
		// Data-manager+19680 offsets8,12,16. Negative/NaN samples are rejected.
		uint32_t gainBits,luxBits,lumaBits;
	};
	enum class Action { Set31288,Set31480,Set31678 };
	/* Reset children remain explicit dependencies; their effects on this state
	 * are visible before subsequent branches, just as in the original caller.
	 * A failed dependency aborts further publication; earlier mutations remain.
	 * General SetPara tail385e4/387fc is outside this case-specific publisher.
	 */
	template<class Backend>
	static bool publish(State &s,Payload &p,Backend &b) {
		p.setWord(80,p.preflashState()==1);
		if(p.ledAssisted()==1){
			if(s.ledLatch)p.setWord(72,0);
			else{s.ledLatch=1;s.field326=-1;}
		}else{
			s.ledLatch=0;if(s.field326==-1)s.field326=0;
		}
		if(p.ledAssisted()==1){
			if(!b.invoke(Action::Set31288,s,0)||!b.invoke(Action::Set31480,s,0))return false;
			if(s.field28){
				if(s.field88==1&&!b.invoke(Action::Set31678,s,1))return false;
			}else{
				s.field32=1;if(!b.invoke(Action::Set31288,s,1))return false;
			}
		}
		s.shared=p;
		if(p.currentGain()>=0)s.gainBits=p.word(12);
		if(p.luxIndex()>=0)s.luxBits=p.word(0);
		if(p.currentLuma()>=0)s.lumaBits=p.word(8);
		return true;
	}
};
} // namespace libcamera::caihong

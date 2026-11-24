/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
namespace libcamera::caihong {
/* Native8920C reset,8975C monitor input and8F090 selected PD tracker dispatch.
 * Output is the original ten-word public record, with its reserved bits intact.
 */
struct NativePdTracker {
	struct Snapshot { std::array<uint32_t,4> words;uint8_t type,byte17;uint16_t reserved;uint32_t word20; };
	struct ResetState {
		uint32_t field104,field116,status;
		uint64_t field120;
		uint8_t index;
		std::array<Snapshot,5> samples;
		std::array<int64_t,5> positions;
	};
	static void reset(ResetState&s)
	{
		s.field104=s.field116=0;s.field120=0;s.status=4;s.index=0;s.samples={};s.positions={};
		for(auto &sample:s.samples)sample.type=0xff;
	}
	struct InputState { uintptr_t address;Snapshot snapshot;uint32_t stable; };
	struct InputFrame { uint32_t stable,scene,field1360,maximum,defaultPosition,field1364; };
	static void input(InputState&s,InputFrame&f,uintptr_t address,const Snapshot&snapshot,uint32_t field840)
	{
		s.address=address;s.snapshot=snapshot;s.snapshot.word20=field840;s.stable=f.stable;
		if(f.scene==1&&f.field1360)f.maximum=f.defaultPosition-f.field1364;
	}
	struct State { uintptr_t context;uint32_t force;std::array<uint32_t,10> result; };
	struct Frame { uintptr_t context;uint32_t enabled,aux72,mode,field44;uint16_t current; };
	template<class Backend>
	static std::optional<uint32_t> process(State&s,Frame&f,std::array<uint32_t,10>&output,Backend&b)
	{
		s.context=f.context;
		if(!f.enabled){s.result[3]=0;s.result[8]=2;s.result[0]=f.current;output=s.result;return 0;}
		if(!b.update(s,f))return std::nullopt;
		if(f.aux72==1&&(f.mode==2||f.field44==1)){
			s.force=1;if(!b.history(s,f))return std::nullopt;
		}else s.force=0;
		if((s.result[8]|2u)==2u){output=s.result;return 0;}
		auto detected=b.detect(s,f);if(!detected)return std::nullopt;
		if(!*detected){if(!b.range(s,f))return std::nullopt;output=s.result;return 0;}
		return 1;
	}
};
} // namespace libcamera::caihong

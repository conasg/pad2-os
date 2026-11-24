/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_transitions.h"

namespace libcamera::caihong {
/* Native 77F24/779C8. Snapshot getter values are stable within one call.
 * Offsets are retained where upstream meanings are not yet established.
 */
struct NativeFocusMonitorPolicy {
	struct Monitor {
		int32_t offset;
		uint32_t count824, count828;
		uint8_t type;
		bool positionOverride;
		uint16_t overridePosition;
	};
	struct Frame {
		uint64_t number;
		uint16_t position;
		uint8_t index;
		uint32_t field192, field188;
		int32_t field2696, bound5, bound6, indexedOffset;
		uint32_t indexedConfidence;
		float field3524, field3568;
	};
	static int32_t add(int32_t a,int32_t b) { return std::bit_cast<int32_t>(uint32_t(a)+uint32_t(b)); }
	static int32_t sub(int32_t a,int32_t b) { return add(a,static_cast<int32_t>(uint32_t(0)-uint32_t(b))); }
	static bool hysteresis(int32_t &counter,const Frame &f,const Monitor &m)
	{
		int32_t reference=add(m.offset,f.position);
		int32_t selected=m.positionOverride?m.overridePosition:reference;
		int32_t difference=sub(reference,selected);
		if(f.field192) {
			int32_t capped=counter>=3?3:counter;
			counter=((m.type==1||m.type==0||m.type==2)&&difference<200)?sub(capped,1):3;
			return counter>0;
		}
		bool increase=difference>300&&(m.type==2||m.type==0||(m.type==1&&f.number<30));
		counter=increase?add(counter,1):0;
		return counter>5;
	}
	static bool bounds(const Frame &f,const Monitor &m)
	{
		if(f.index<2)return false;
		int32_t reference=add(m.offset,f.position);
		int32_t selected=m.positionOverride?m.overridePosition:reference;
		int32_t difference=sub(reference,selected);
		int32_t target=f.indexedConfidence>200?add(f.indexedOffset,f.position):0;
		int32_t delta=sub(target,reference);
		uint32_t magnitude=delta>=0?uint32_t(delta):uint32_t(sub(reference,target));
		if(f.field188) {
			bool reject=m.type==2&&((m.count824>=3&&m.count828>11)||
			             (magnitude<=199&&add(delta,difference)<0));
			bool rejectZero=m.type==0&&(difference<0||m.count828>12);
			return f.field2696<=f.bound6&&!reject&&!rejectZero&&f.field3524>=5.5f&&
			       f.field3568>=-1.8f&&f.field3568<=4.5f;
		}
		bool signal=false;
		if(m.type==2&&m.count824<=2&&m.count828<=11)
			signal=magnitude>350||(magnitude>200&&difference>350)||difference>200||sub(target,selected)>200;
		return (signal||(m.type==0&&m.count828<4&&difference>350))&&f.field2696<f.bound5&&
		       f.field3524>6.0f&&f.field3568>=1.0f&&f.field3568<=4.0f;
	}
};
} // namespace libcamera::caihong

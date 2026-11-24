/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_hsf_history.h"
#include <cmath>
#include <span>
namespace libcamera::caihong {
/* Original ABAD0/ABD64 gyro-dependent sample weights and AC100 smoothing.
 * Uses decoded tuning; all opaque record fields remain unchanged.
 */
struct NativeHsfNormalize {
	using Record=NativeHsfHistory::Record;
	enum class SingleSample { Reject, PreserveSource };
	struct Configuration { bool enabled, difference; float upper, lower, floor; };
	static float weight(float v, const Configuration &c)
	{
		float w=1;
		if (v > c.upper) w=c.floor;
		else if (v >= c.lower) w=std::fma(c.floor, v-c.lower, -(v-c.lower))/(c.upper-c.lower)+1;
		if (w > 1) w=1;
		if (!(w >= 0)) w=0;
		return w;
	}
	static bool weights(const std::array<Record,100> &records, uint32_t count,
	                    const Configuration &c, std::array<float,100> &out)
	{
		if (count > 100) return false;
		for (uint32_t i=0;i<count;++i) {
			float value=records[i].magnitude();
			if (c.difference) {
				if (!i) value=std::abs(records[0].magnitude()-records[1].magnitude());
				else if(i+1==count) value=std::abs(records[i].magnitude()-records[i-1].magnitude());
				else value=(std::abs(records[i].magnitude()-records[i+1].magnitude())+
				            std::abs(records[i].magnitude()-records[i-1].magnitude()))*0.5f;
			}
			out[i]=weight(value,c);
		}
		return true;
	}
	static std::optional<uint32_t> normalize(const std::array<Record,100> &sorted,
	                                        std::array<Record,100> &normalized,
	                                        uint32_t count, const Configuration &c,
	                                        SingleSample single=SingleSample::Reject)
	{
		if (count > 100) return std::nullopt;
		for(uint32_t i=0;i<count;++i) normalized[i]=sorted[i];
		if (!c.enabled) return 0;
		std::array<float,100> w{};w.fill(1);
		if(!weights(sorted,count,c,w)) return std::nullopt;
		// The native first endpoint reads a second record/weight unconditionally.
		// Its only valid smoothing domain has at least two records.
		if(count==1) {
			if(single==SingleSample::Reject)return std::nullopt;
			// Safe compatibility policy, not a reproduction of uninitialized memory.
			// AA72C rejects a fitting window with fewer than three samples.
			normalized[0].words[11]=std::bit_cast<uint32_t>(w[0]);
			return 1;
		}
		for(uint32_t i=0;i<count;++i) {
			float value;
			if(!i) {
				float a=w[0]*1.5f,b=w[1]*0.5f,total=a+b;
				value=!(total>0) ? sorted[0].focus() :
				      std::fma(sorted[0].focus(),a,sorted[1].focus()*b)*(1.0f/total);
			} else if(i+1==count) {
				float a=w[i]*1.5f,b=w[i-1]*0.5f,total=b+a;
				value=!(total>0) ? sorted[i].focus() :
				      std::fma(sorted[i-1].focus(),b,sorted[i].focus()*a)/total;
			} else {
				float a=w[i+1]*0.5f,b=w[i-1]*0.5f,total=(a+w[i])+b;
				value=!(total>0) ? sorted[i].focus() :
				      std::fma(sorted[i-1].focus(),b,std::fma(sorted[i].focus(),w[i],sorted[i+1].focus()*a))/total;
			}
			normalized[i].words[1]=std::bit_cast<uint32_t>(value);
			normalized[i].words[11]=std::bit_cast<uint32_t>(w[i]);
		}
		return count;
	}
};
} // namespace libcamera::caihong

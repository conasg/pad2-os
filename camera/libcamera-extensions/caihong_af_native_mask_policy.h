/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>

namespace libcamera::caihong {
/* Native 78794 region mask predicate. Axis order follows the input fields.
 * Reject invalid storage/16-bit loop domains instead of native out-of-bounds
 * reads or a wrapping infinite loop; valid domains follow native float32 math.
 */
struct NativeFocusMaskPolicy {
	struct Frame {
		uint32_t width,height,source12628,source12624,x,y,extentX,extentY;
		int32_t threshold;
		uint32_t required,enabled;
	};
	static std::optional<bool> evaluate(const Frame &f,std::span<const uint8_t> grid)
	{
		if(grid.empty()||!f.enabled)return false;
		if(!f.width||!f.height||f.width>65535||f.height>65535||
		   uint64_t(f.width)*f.height*2>grid.size())return std::nullopt;
		auto coordinate=[](uint32_t cells,uint32_t value,uint32_t source) {
			float product=float(cells)*float(value);
			float scaled=product/float(source);
			float clipped=std::fmin(std::fmax(scaled,0.0f),float(cells-1));
			return uint32_t(clipped);
		};
		uint32_t x0=coordinate(f.width,f.x,f.source12628)&0xffff;
		uint32_t y0=coordinate(f.height,f.y,f.source12624)&0xffff;
		uint32_t x1=coordinate(f.width,f.x+f.extentX,f.source12628);
		uint32_t y1=coordinate(f.height,f.y+f.extentY,f.source12624);
		uint32_t count=0;
		if(x0<=x1&&y0<=y1)for(uint32_t y=y0;y<=y1;++y)for(uint32_t x=x0;x<=x1;++x) {
			size_t i=size_t(y)*f.width+x;
			if(grid[size_t(f.width)*f.height+i]==1&&f.threshold<int32_t(grid[i]))++count;
		}
		return count>f.required;
	}
};
} // namespace libcamera::caihong

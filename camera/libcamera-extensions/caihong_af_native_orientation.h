/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <cmath>
#include <cstdint>
namespace libcamera::caihong {
/* Original AFConfigHVRatioType69f64, not an AF/video mode selector.
 * Gravity input context3508/3516/3520 and selected tuning+60..72 select
 * horizontal/vertical metric blending at HAF5960 and shared1404.
 * No assumption about the Linux sensor's coordinate transform or freshness.
 */
struct NativeAfOrientation {
	struct Gravity {uint32_t enabled;float x,y;};
	struct Configuration {float xLandscape,yLandscape,xPortrait,yPortrait;};
	static uint32_t select(const Gravity &g,const Configuration &c) {
		if(!g.enabled)return 0;
		float x=std::fabs(g.x),y=std::fabs(g.y);
		// Preserve ARM64 FCMP/FCCMP unordered branches, not just finite cases.
		if(x>c.xLandscape&&!(y>=c.yLandscape))return 1;
		if(!(x>=c.xPortrait)&&y>c.yPortrait)return 2;
		return 0;
	}
};
} // namespace libcamera::caihong

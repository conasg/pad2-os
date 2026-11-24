/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cmath>
#include <optional>
#include <span>
namespace libcamera::caihong {
/* Original quadratic regression AA204. Float inputs, double accumulators,
 * explicit fused operations preserve the original AArch64 evaluation order.
 * AA72C enforces at least three samples before requesting a fit.
 */
struct NativeHsfFit {
	static std::optional<std::array<float,3>> quadratic(std::span<const float> x,
	                                                std::span<const float> y)
	{
		if(x.size()<3 || x.size()>100 || x.size()!=y.size())return std::nullopt;
		double sx=0,sy=0,sxy=0,sxx=0,sxxy=0,sxxx=0,sxxxx=0;
		for(size_t i=0;i<x.size();++i) {
			double a=x[i],b=y[i],square=a*a,cube=square*a;
			sx+=a;sy+=b;sxy=std::fma(b,a,sxy);sxx+=square;
			sxxy=std::fma(square,b,sxxy);sxxx+=cube;sxxxx=std::fma(cube,a,sxxxx);
		}
		double inv=1.0/double(x.size());
		double xx=std::fma(-(sx*sx),inv,sxx);
		double xxx=std::fma(-(sx*sxx),inv,sxxx);
		double xxy=std::fma(-(sxx*sy),inv,sxxy);
		double xy=std::fma(-(sx*sy),inv,sxy);
		double xxxx=std::fma(-(sxx*sxx),inv,sxxxx);
		double invxx=1.0/xx;
		double numerator=std::fma(-(xxx*xy),invxx,xxy);
		double denominator=std::fma(-(xxx*xxx),invxx,xxxx);
		double a=numerator/denominator;
		double b=std::fma(-a,xxx,xy)*invxx;
		double c=(sy-std::fma(a,sxx,b*sx))*inv;
		return std::array<float,3>{float(a),float(b),float(c)};
	}
};
} // namespace libcamera::caihong

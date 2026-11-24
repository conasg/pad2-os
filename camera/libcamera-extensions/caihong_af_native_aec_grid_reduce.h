/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <span>
#include <cstdint>
namespace libcamera::caihong {
/* Original custom AEC4FE1C..4FEEC and50494..504BC only. Inputs are ALREADY
 * converted/clipped lumas, not raw Bayer/YUV. No channel conversion, selection,
 * calibration, crop policy or actual Linux source integration is supplied here.
 */
struct NativeAecAfGridReduce {
 static bool dimensions(uint32_t width,uint32_t height){return width>=16&&height>=16&&width<=1024&&height<=1024&&width%16==0&&height%16==0;}
 static bool accumulate4(std::span<float>grid,uint32_t width,uint32_t height,uint32_t index,const std::array<float,4>&luma){
  if(grid.size()!=256||!dimensions(width,height)||index%4||index>width*height-4)return false;
  uint32_t row=index/width,column=index%width;
  uint32_t offset=(row/(height/16))*16;
  for(uint32_t lane=0;lane<4;++lane){uint32_t cell=offset+(column+lane)/(width/16);grid[cell]=grid[cell]+luma[lane];}
  return true;
 }
 static bool normalize(std::span<float>grid,uint32_t width,uint32_t height){
  if(grid.size()!=256||!dimensions(width,height))return false;
  float denominator=float((width/16)*(height/16));for(float&value:grid)value=value/denominator;return true;
 }
};
}

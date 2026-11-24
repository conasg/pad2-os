/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
namespace libcamera::caihong {
/* Original SM8650 CamX CAFStats10::UpdateHWROI759660. The saved decompiler
 * omitted two integer arguments. Its third integer is diagnostic-only; the
 * fourth selects a legacy record field when exactly1. Grid mode ignores both.
 * Output is raw hardware/statistics geometry, not physical pixel extents.
 */
struct NativeCafHwRoi {
 static constexpr size_t Bytes=1712;
 using Output=std::array<uint8_t,Bytes>;
 static uint32_t read(std::span<const uint8_t>s,size_t at){
  uint32_t v=0;for(unsigned i=0;i<4;i++)v|=uint32_t(s[at+i])<<(8*i);return v;
 }
 static void write(Output&out,size_t at,uint32_t v){for(unsigned i=0;i<4;i++)out[at+i]=v>>(8*i);}
 static bool convert(std::span<const uint8_t>source,Output&out,uint32_t legacySelector){
  if(source.size()!=Bytes||!source.data())return false;
  uintptr_t a=reinterpret_cast<uintptr_t>(source.data()),b=reinterpret_cast<uintptr_t>(out.data());
  if((a<=b?b-a:a-b)<Bytes)return false; // Separate owned objects, as in original caller.
  uint32_t mode=read(source,1708);
  Output next{};
  if(mode==0){
   uint32_t columns=read(source,1700),rows=read(source,1704);
   if(columns>48||rows>48)return false;
   // Original aborts on zero active sizes; reject without mutating ownership.
   for(uint32_t i=0;i<columns;i++)if(!read(source,1316+4*i))return false;
   for(uint32_t i=0;i<rows;i++)if(!read(source,1508+4*i))return false;
   std::copy_n(source.begin()+1308,8,next.begin()+1308);
   std::copy_n(source.begin()+1700,8,next.begin()+1700);
   for(uint32_t i=0;i<columns;i++)write(next,1316+4*i,read(source,1316+4*i)-1);
   for(uint32_t i=0;i<rows;i++)write(next,1508+4*i,read(source,1508+4*i)-1);
  }else if(mode==1){
   uint32_t count=read(source,1296),valid=0;
   if(count>36)return false;
   for(uint32_t i=0;i<count;i++)if(read(source,36*i+24)==1){
    std::copy_n(source.begin()+36*i,36,next.begin()+36*valid);
    if(legacySelector!=1)write(next,36*valid+28,read(source,36*i+20));
    ++valid;
   }
   write(next,1296,valid);
  }else return false;
  out=next;return true;
 }
};
} // namespace libcamera::caihong

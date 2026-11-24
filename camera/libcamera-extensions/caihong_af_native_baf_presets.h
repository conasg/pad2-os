/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <vector>
#include <span>
#include <cstdint>
namespace libcamera::caihong {
/* Original54684 preset-list semantic fields/order. Type0 inserts at front,
 * other types at back; index is the input ordinal, native flag1iff type0.
 * Owns entries rather than emulating vendor allocator links/padding. Mapping
 * this list into the outer controller's token graph remains a separate task.
 */
class NativeAfBafPresets {
public:
 struct Entry {uint32_t type;uint16_t index;uint32_t nativeFlag;};
 static constexpr size_t Capacity=256;
 bool configure(std::span<const uint32_t>types){
  if(types.size()>Capacity)return false;
  std::vector<Entry>next;next.reserve(types.size());
  for(size_t i=types.size();i;--i)if(!types[i-1])next.push_back({0,uint16_t(i-1),1});
  for(size_t i=0;i<types.size();++i)if(types[i])next.push_back({types[i],uint16_t(i),0});
  entries_=std::move(next);return true;
 }
 std::span<const Entry>entries()const{return entries_;}
private:std::vector<Entry>entries_;
};
}

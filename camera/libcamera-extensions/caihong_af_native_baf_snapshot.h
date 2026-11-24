/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
namespace libcamera::caihong {
/* Original OnePlus adapter Process217B310, input type0, conversion prefix only.
 * Own all180 entries: Android copies complete fixed arrays, even for fewer ROIs.
 * Startup-invalid input preserves the previous snapshot, including its token.
 * Association is the adapter's latched AF request token (SetPara type35).
 * Its relationship to capture timestamps/lens settling is still open. */
struct NativeBafSnapshot {
 static constexpr size_t Capacity=180;
 struct Arrays {
  std::array<std::array<uint64_t,Capacity>,6> wide;
  std::array<std::array<uint32_t,Capacity>,3> counts;
 };
 struct View {
  uint32_t regions,startup;
  uint64_t association;
  std::array<std::span<const uint64_t>,6> wide;
  std::array<std::span<const uint32_t>,3> counts;
 };
 uint32_t regions=0,startup=1;
 uint64_t association=0;
 Arrays arrays{};
 bool update(const View &input) {
  if(input.startup==1)return true; // Android still submits the old descriptor.
  if(input.regions>Capacity)return false;
  for(const auto &v:input.wide)if(v.size()<Capacity)return false;
  for(const auto &v:input.counts)if(v.size()<Capacity)return false;
  for(size_t i=0;i<6;++i)std::copy_n(input.wide[i].begin(),Capacity,arrays.wide[i].begin());
  for(size_t i=0;i<3;++i)std::copy_n(input.counts[i].begin(),Capacity,arrays.counts[i].begin());
  regions=input.regions;startup=input.startup;association=input.association;return true;
 }
};
} // namespace libcamera::caihong

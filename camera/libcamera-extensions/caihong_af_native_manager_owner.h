/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_manager_initialize.h"
#include "caihong_af_native_context_owner.h"
namespace libcamera::caihong {
/* Owns the manager, three four-node maps, context and eleven buffers.
 * Tuning data and its logical tokens are borrowed from a longer-lived owner.
 * Fresh-context startup only; no Android process-global context sharing.
 */
class NativeAfManagerOwner {
 using B=std::span<uint8_t>;using R=std::span<const uint8_t>;
 std::vector<uint8_t>manager_,nodes_;
 std::unique_ptr<NativeAfContextOwner>context_;
 NativeAfManagerOwner():manager_(22608),nodes_(480){}
public:
 struct Plan {uint64_t self,context;std::array<uint64_t,11>buffers;std::array<uint64_t,12>nodes;};
 static std::unique_ptr<NativeAfManagerOwner> create(const Plan&p,R ambient,R init,R descriptor,R pairs,
   std::span<const NativeAfRuntimeSettings::Record>settings){
  if(ambient.size()!=22608||init.size()<184||descriptor.size()!=424||pairs.size()!=96)return {};
  uint64_t selected,roi,common;std::memcpy(&selected,init.data()+176,8);
  std::memcpy(&roi,descriptor.data()+136,8);std::memcpy(&common,descriptor.data(),8);
  if(!selected||!roi||!common)return {};
  std::vector<std::pair<uint64_t,size_t>>regions{{p.self,22608},{p.context,NativeAfContextInitialize::Size}};
  for(size_t i=0;i<11;++i)regions.emplace_back(p.buffers[i],i==10?280:800);
  for(auto t:p.nodes)regions.emplace_back(t,40);
  for(size_t i=0;i<regions.size();++i){auto[a,n]=regions[i];if(!a||a>UINT64_MAX-n)return {};
   for(size_t j=0;j<i;++j){auto[b,m]=regions[j];if(a<b+m&&b<a+n)return {};}}
  auto result=std::unique_ptr<NativeAfManagerOwner>(new NativeAfManagerOwner);
  std::copy(ambient.begin(),ambient.end(),result->manager_.begin());
  auto temporary=std::vector<uint8_t>(init.begin(),init.end());std::fill_n(temporary.begin()+176,8,0);
  if(!NativeAfManagerInitialize::construct(result->manager_,p.self,p.context,temporary,p.nodes,result->nodes_))return {};
  result->context_=NativeAfContextOwner::create(p.buffers,descriptor,settings);if(!result->context_)return {};
  NativeAfContextInitialize::put(result->manager_,21616,selected);
  B bytes=result->manager_;
  if(!NativeAfTuningBind::positionKnots(bytes.subspan(21440,96),pairs)||
     !NativeAfTuningBind::roi(bytes.subspan(19680,1752),roi,common))return {};
  return result;
 }
 R manager()const{return manager_;}
 R node(size_t i)const{return i<12?R(nodes_).subspan(i*40,40):R{};}
 const NativeAfContextOwner&context()const{return *context_;}
};
}

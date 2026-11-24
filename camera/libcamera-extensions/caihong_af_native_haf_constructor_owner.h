/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_haf_initialize.h"
#include "caihong_af_native_outer_initialize.h"
#include "caihong_af_native_primary_initialize.h"
#include "caihong_af_native_inner_initialize.h"
#include "caihong_af_native_arbitration_initialize.h"
#include "caihong_af_native_baf_presets.h"
#include "caihong_af_native_control_initialize.h"
#include "caihong_af_native_cold_start.h"
#include <map>
#include <stdexcept>
#include <memory>
#include <vector>
namespace libcamera::caihong {
/* Owned constructor graph for original50E98. It owns HAF, CAF/HC/fine/producer,
 * auxiliary control, primary objects and context bytes. Manager/tuning and any
 * nested context-buffer tokens remain caller-owned borrowed dependencies.
 * This is constructor ownership only, before original53E64configuration.
 * New allocations explicitly start zero; original undefined inner/search
 * stack residues are supplied as zero, not claimed Android ambient values.
 */
class NativeHafConstructorOwner {
public:
 struct Plan {
  uint64_t self,manager,context,caf,hillClimb,fine,producer,control,primary,pd,tof;
  uint32_t firstEnable,secondEnable;
  std::array<uint64_t,3>vtables;
 };
 using R=std::span<const uint8_t>;using B=std::span<uint8_t>;
 static uint32_t kind(const Plan&p){return p.secondEnable==1?(p.firstEnable==1?2:1):0;}
private:
 Plan plan_{};
 std::vector<uint64_t>bafNodes_;
 std::map<uint64_t,std::vector<uint8_t>>regions_;
 B add(uint64_t token,size_t bytes){auto[i,ok]=regions_.emplace(token,std::vector<uint8_t>(bytes));if(!ok)throw std::runtime_error("duplicate constructor token");return i->second;}
 static bool valid(const Plan&p){
  if(!p.self||p.self>UINT64_MAX-7680)return false;
  if(!p.manager)return !p.context&&!p.caf&&!p.hillClimb&&!p.fine&&!p.producer&&!p.control&&!p.primary&&!p.pd&&!p.tof;
  auto k=kind(p);if(!p.vtables[k]||(k==2&&(!p.vtables[0]||!p.vtables[1])))return false;
  std::vector<std::pair<uint64_t,size_t>>ranges{{p.self,7680},{p.manager,22608},{p.context,NativeAfContextInitialize::Size},{p.caf,32},{p.hillClimb,2008},{p.fine,1400},{p.producer,15080},{p.control,24},{p.primary,k==0?520u:k==1?96u:424u}};
  if(k==2){ranges.emplace_back(p.pd,520);ranges.emplace_back(p.tof,96);}else if(p.pd||p.tof)return false;
  for(size_t i=0;i<ranges.size();++i){auto[x,n]=ranges[i];if(!x||x>UINT64_MAX-n)return false;for(size_t j=0;j<i;++j){auto[y,m]=ranges[j];if(x<=y?y-x<n:x-y<m)return false;}}
  return true;
 }
public:
 static std::unique_ptr<NativeHafConstructorOwner>create(const Plan&p,R initialRoot,R initialContext,R depth,R aec,R motion,int32_t reference){
  if(!valid(p)||initialRoot.size()!=7680||(p.manager?initialContext.size()!=NativeAfContextInitialize::Size:!initialContext.empty()))return {};
  auto result=std::unique_ptr<NativeHafConstructorOwner>(new NativeHafConstructorOwner);result->plan_=p;auto root=result->add(p.self,7680);std::copy(initialRoot.begin(),initialRoot.end(),root.begin());B context;
  if(p.manager){
   context=result->add(p.context,NativeAfContextInitialize::Size);std::copy(initialContext.begin(),initialContext.end(),context.begin());
   auto caf=result->add(p.caf,32),hc=result->add(p.hillClimb,2008),fine=result->add(p.fine,1400),producer=result->add(p.producer,15080);
   using Inner=NativeInnerAfInitialize;
   if(!Inner::initialize(Inner::Object::HillClimb,hc,{})||!Inner::initialize(Inner::Object::Fine,fine,{})||!Inner::initialize(Inner::Object::Producer,producer,{})||!Inner::bind(caf,hc,p.hillClimb,p.fine,p.producer))return {};
   if(!NativeOuterAfInitialize::control(result->add(p.control,24)))return {};
   auto k=kind(p);auto primary=result->add(p.primary,k==0?520:k==1?96:424);
   if(k==0){if(!NativePrimaryAfInitialize::pd(primary,p.vtables[0],p.manager)||!NativePrimaryAfInitialize::resetPd(primary))return {};}
   else if(k==1){if(!NativePrimaryAfInitialize::tof(primary,p.vtables[1],p.manager)||!NativePrimaryAfInitialize::resetTof(primary))return {};}
   else {if(!NativePrimaryAfInitialize::pd(result->add(p.pd,520),p.vtables[0],p.manager)||!NativePrimaryAfInitialize::tof(result->add(p.tof,96),p.vtables[1],p.manager)||!NativePrimaryAfInitialize::combined(primary,context,p.vtables[2],p.manager,p.pd,p.tof)||!NativePrimaryAfInitialize::resetCombined(primary,context,result->regions_.at(p.pd),result->regions_.at(p.tof)))return {};}
  }
  std::array<uint8_t,848>search;std::copy_n(initialRoot.begin()+360,848,search.begin());
  std::array<uint8_t,2408>arbitration;std::copy_n(initialRoot.begin()+3416,2408,arbitration.begin());
  std::array<uint8_t,32>fullSweep;std::copy_n(initialRoot.begin()+5840,32,fullSweep.begin());
  std::array<uint8_t,24>control;std::copy_n(initialRoot.begin()+5872,24,control.begin());
  if(!NativeOuterAfInitialize::search(search,p.manager,p.caf,p.control,p.primary,p.firstEnable,p.secondEnable,{})||!NativeAfArbitrationInitialize::initialize(arbitration,context,p.manager,depth,aec,motion,reference)||!NativeOuterAfInitialize::fullSweep(fullSweep,p.manager)||!NativeOuterAfInitialize::control(control)||!NativeHafInitialize::assemble(root,p.self,p.manager,search,arbitration,fullSweep,control))return {};
  return result;
 }
 /* Original53E64configuration, with declared absent Android properties/cache.
  * Returns a complete private clone on success; original owner never mutates.
  * Caller supplies selected metric preset types, fresh logical node identities,
  * resolved property values and selected auxiliary default position explicitly.
  */
 std::unique_ptr<NativeHafConstructorOwner>configured(R init,uint32_t defaultPosition,
    std::span<const uint32_t>types,std::span<const uint64_t>nodeTokens,
    std::array<int32_t,3>properties={})const{
  using Init=NativeAfContextInitialize;
  auto read64=[](R b,size_t at){uint64_t v;std::memcpy(&v,b.data()+at,8);return v;};
  auto read32=[](R b,size_t at){uint32_t v;std::memcpy(&v,b.data()+at,4);return v;};
  if(!plan_.manager||init.size()<176||types.size()!=nodeTokens.size()||types.size()>NativeAfBafPresets::Capacity)return {};
  auto oldRoot=region(plan_.self);if(oldRoot.size()!=7680||read64(oldRoot,3400)!=plan_.manager||read64(oldRoot,688)!=plan_.primary)return {};
  const uint64_t sentinel=plan_.self+7592;
  if(read64(oldRoot,7608)!=bafNodes_.size())return {};
  std::vector<uint64_t>seen;auto token=read64(oldRoot,7592),previous=sentinel;
  while(token!=sentinel){
   if(seen.size()>=bafNodes_.size()||std::find(seen.begin(),seen.end(),token)!=seen.end()||std::find(bafNodes_.begin(),bafNodes_.end(),token)==bafNodes_.end())return {};
   auto node=region(token);if(node.size()!=32||read64(node,8)!=previous)return {};seen.push_back(token);previous=token;token=read64(node,0);
  }
  if(seen.size()!=bafNodes_.size()||read64(oldRoot,7600)!=previous)return {};
  for(size_t i=0;i<nodeTokens.size();++i){
   auto x=nodeTokens[i];if(!x||x>UINT64_MAX-32)return {};
   auto overlap=[&](uint64_t y,size_t n){return x<=y?y-x<32:x-y<n;};
   if(overlap(plan_.manager,22608))return {};
   for(const auto&[at,bytes]:regions_)if(overlap(at,bytes.size()))return {};
   for(size_t j=0;j<i;++j)if(overlap(nodeTokens[j],32))return {};
  }
  NativeAfBafPresets presets;if(!presets.configure(types))return {};
  auto result=std::unique_ptr<NativeHafConstructorOwner>(new NativeHafConstructorOwner(*this));
  B root=result->regions_.at(plan_.self),context=result->regions_.at(plan_.context),primary=result->regions_.at(plan_.primary);
  Init::put(root,5904,uint64_t(0x100000000));Init::put(root,5912,uint32_t(1));Init::put(root,5920,uint32_t(1));Init::put(root,3408,uint32_t(0));Init::put(root,5896,uint32_t(0));Init::put(root,5956,uint64_t(0));Init::put(root,0,uint64_t(0));Init::put(root,8,uint64_t(0));Init::put(root,16,uint64_t(0x1000100000000));Init::put(root,5924,uint64_t(0));Init::put(root,5932,uint16_t(0));Init::put(root,5956+214*8,uint64_t(0));Init::put(root,5936,uint32_t(0));std::fill_n(root.begin()+328,16,0);std::fill_n(root.begin()+5940,16,0);
  for(size_t i=0;i<3;++i)Init::put(root,5964+i*4,read32(init,156+i*4));
  auto k=kind(plan_);
  if(k==0){if(!NativePrimaryAfInitialize::resetPd(primary))return {};}
  else if(k==1){if(!NativePrimaryAfInitialize::resetTof(primary))return {};}
  else if(!NativePrimaryAfInitialize::resetCombined(primary,context,result->regions_.at(plan_.pd),result->regions_.at(plan_.tof)))return {};
  if(!NativeOuterAfInitialize::control(root.subspan(5872,24))||!NativeAfControlInitialize::control(context,init)||!NativeAfControlInitialize::properties(context,properties[0],properties[1],properties[2])||!NativeAfControlInitialize::temperature(context,init.subspan(64,88)))return {};
  for(auto at:result->bafNodes_)result->regions_.erase(at);
  result->bafNodes_.assign(nodeTokens.begin(),nodeTokens.end());
  for(auto at:nodeTokens)result->add(at,32);
  auto order=presets.entries();
  for(size_t i=0;i<order.size();++i){
   auto entry=order[i];B node=result->regions_.at(nodeTokens[entry.index]);
   Init::put(node,0,i+1<order.size()?nodeTokens[order[i+1].index]:sentinel);Init::put(node,8,i?nodeTokens[order[i-1].index]:sentinel);Init::put(node,16,entry.type);Init::put(node,20,entry.index);Init::put(node,24,entry.nativeFlag);
  }
  Init::put(root,7592,order.empty()?sentinel:nodeTokens[order.front().index]);Init::put(root,7600,order.empty()?sentinel:nodeTokens[order.back().index]);Init::put(root,7608,uint64_t(order.size()));Init::put(root,5956+213*8,UINT64_MAX);
  if(!NativeAfColdStart::initialize(context,defaultPosition))return {};
  auto sweep=root.subspan(5840,32);Init::put(sweep,20,uint32_t(0));Init::put(sweep,18,uint16_t(0));Init::put(sweep,28,uint32_t(0));Init::put(sweep,8,uint32_t(1));Init::put(context,16,read32(root,5908));return result;
 }
 R region(uint64_t token)const{auto i=regions_.find(token);return i==regions_.end()?R{}:R(i->second);}
 size_t regions()const{return regions_.size();}
};
}

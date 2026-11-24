/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_tuning_owner.h"
#include "caihong_af_native_manager_owner.h"
#include "caihong_af_native_haf_constructor_owner.h"
namespace libcamera::caihong {
/* Single mutable region registry after full manager/HAF/configuration startup.
 * Immutable parsed tuning is held for this entire owner's lifetime. Temporary
 * constructor owners are discarded after merging; there is one logical context.
 * Explicit fresh allocation/zero undefined-stack and absent-cache domain.
 */
class NativeAfStartupOwner {
 using R=std::span<const uint8_t>;
 std::shared_ptr<const NativeAfTuningOwner>tuning_;
 std::map<uint64_t,std::vector<uint8_t>>regions_;
 NativeAfStartupOwner()=default;
 static uint64_t q(R b,size_t o){uint64_t v;std::memcpy(&v,b.data()+o,8);return v;}
 static uint32_t w(R b,size_t o){uint32_t v;std::memcpy(&v,b.data()+o,4);return v;}
 bool add(uint64_t token,R bytes){
  if(bytes.empty()||tuning_->intersects(token,bytes.size()))return false;
  auto next=regions_.lower_bound(token);if(next!=regions_.end()&&next->first<token+bytes.size())return false;
  if(next!=regions_.begin()){auto previous=std::prev(next);if(previous->first+previous->second.size()>token)return false;}
  regions_.emplace(token,std::vector<uint8_t>(bytes.begin(),bytes.end()));return true;
 }
public:
 static std::unique_ptr<NativeAfStartupOwner>create(std::shared_ptr<const NativeAfTuningOwner>tuning,
   const NativeAfManagerOwner::Plan&manager,const NativeHafConstructorOwner::Plan&haf,
   R managerAmbient,R rootAmbient,R init,std::span<const uint64_t>presetNodes){
  if(!tuning||haf.manager!=manager.self||haf.context!=manager.context||init.size()<184)return {};
  auto descriptor=tuning->descriptor();auto selected=q(init,176);
  if(tuning->read(selected,424).data()!=descriptor.data())return {};
  auto module=[&](size_t offset,size_t n){return tuning->read(q(descriptor,offset),n);};
  auto first=module(48,28),second=module(64,28),fine=module(80,80),aux=module(120,168),metric=module(112,40);
  if(first.empty()||second.empty()||fine.empty()||aux.empty()||metric.empty()||
     w(first,24)!=haf.firstEnable||w(second,24)!=haf.secondEnable)return {};
  auto index=std::bit_cast<int32_t>(w(fine,76));if(index<0||index>=12)return {};
  auto references=tuning->read(q(fine,40),48);if(references.empty())return {};
  auto count=w(metric,24);if(count>256||count!=presetNodes.size())return {};
  auto rows=tuning->read(q(metric,32),size_t(count)*48);if(count&&rows.empty())return {};
  std::vector<uint32_t>types;for(size_t i=0;i<count;++i)types.push_back(w(rows,i*48));
  auto owner=NativeAfManagerOwner::create(manager,managerAmbient,init,descriptor,tuning->positionPairs(),tuning->settings());if(!owner)return {};
  auto constructed=NativeHafConstructorOwner::create(haf,rootAmbient,owner->context().context(),module(24,240),module(8,96),module(32,96),std::bit_cast<int32_t>(w(references,size_t(index)*4)));if(!constructed)return {};
  auto configured=constructed->configured(init,w(aux,80),types,presetNodes);if(!configured)return {};
  auto out=std::unique_ptr<NativeAfStartupOwner>(new NativeAfStartupOwner);out->tuning_=std::move(tuning);
  if(!out->add(manager.self,owner->manager()))return {};
  for(size_t i=0;i<11;++i)if(!out->add(manager.buffers[i],owner->context().buffer(i)))return {};
  for(size_t i=0;i<12;++i)if(!out->add(manager.nodes[i],owner->node(i)))return {};
  std::vector<uint64_t>tokens{haf.self,haf.context,haf.caf,haf.hillClimb,haf.fine,haf.producer,haf.control,haf.primary};
  if(NativeHafConstructorOwner::kind(haf)==2){tokens.push_back(haf.pd);tokens.push_back(haf.tof);}
  tokens.insert(tokens.end(),presetNodes.begin(),presetNodes.end());
  if(tokens.size()!=configured->regions())return {};
  for(auto token:tokens)if(!out->add(token,configured->region(token)))return {};
  return out;
 }
 R region(uint64_t token)const{auto it=regions_.find(token);return it==regions_.end()?R{}:R(it->second);}
 size_t regions()const{return regions_.size();}
 const auto&registry()const{return regions_;}
 const NativeAfTuningOwner&tuning()const{return *tuning_;}
};
}

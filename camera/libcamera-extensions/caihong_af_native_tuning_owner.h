/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_runtime_settings.h"
#include <map>
#include <memory>
#include <vector>
namespace libcamera::caihong {
/* Immutable parsed OEM tuning input arena, not AF algorithm state or code.
 * Logical addresses stay stable; every view resolves only within an owned
 * region. Parsing the OEM binary into this arena remains an external step.
 * The arena may retain parser auxiliary input allocations. It is private data,
 * not a redistributable firmware artifact or proof of every module's schema.
 */
class NativeAfTuningOwner {
public:
 using R=std::span<const uint8_t>;
 struct Input {uint64_t token;R bytes;};
private:
 std::map<uint64_t,std::vector<uint8_t>>regions_;
 uint64_t selected_{};
 std::vector<NativeAfRuntimeSettings::Record>settings_;
 NativeAfTuningOwner()=default;
 static uint64_t q(R b,size_t n){uint64_t v;std::memcpy(&v,b.data()+n,8);return v;}
 static uint32_t w(R b,size_t n){uint32_t v;std::memcpy(&v,b.data()+n,4);return v;}
public:
 NativeAfTuningOwner(const NativeAfTuningOwner&)=delete;
 NativeAfTuningOwner&operator=(const NativeAfTuningOwner&)=delete;
 R remaining(uint64_t token)const{
  auto it=regions_.upper_bound(token);if(it==regions_.begin())return {};--it;
  const uint64_t offset=token-it->first;if(offset>=it->second.size())return {};
  return R(it->second).subspan(size_t(offset));
 }
 R read(uint64_t token,size_t count)const{auto b=remaining(token);return count&&b.size()>=count?b.first(count):R{};}
 static std::unique_ptr<NativeAfTuningOwner> create(std::span<const Input>inputs,uint64_t selected){
  if(inputs.empty()||inputs.size()>8192||!selected)return {};
  auto out=std::unique_ptr<NativeAfTuningOwner>(new NativeAfTuningOwner);size_t total=0;
  for(const auto&input:inputs){auto n=input.bytes.size();auto t=input.token;
   if(!t||!n||n>64*1024*1024-total||t>UINT64_MAX-n)return {};
   auto next=out->regions_.lower_bound(t);
   if(next!=out->regions_.end()&&next->first<t+n)return {};
   if(next!=out->regions_.begin()){auto previous=std::prev(next);if(previous->first+previous->second.size()>t)return {};}
   out->regions_.emplace(t,std::vector<uint8_t>(input.bytes.begin(),input.bytes.end()));total+=n;
  }
  out->selected_=selected;auto descriptor=out->read(selected,424);if(descriptor.empty())return {};
  // The declared descriptor aliases eighteen modules. Require their common
  // 24-byte header to be owned; consumers still bound-check deeper reads.
  for(size_t i=0;i<18;++i)if(out->read(q(descriptor,i*8),24).empty())return {};
  auto auxiliary=out->read(q(descriptor,120),168);if(auxiliary.empty()||out->read(q(auxiliary,160),96).empty())return {};
  auto extension=out->read(q(descriptor,104),40);if(extension.empty())return {};
  auto count=w(extension,24);if(count>512)return {};auto table=out->read(q(extension,32),size_t(count)*40);if(count&&table.empty())return {};
  for(size_t i=0;i<count;++i){auto row=table.subspan(i*40,40);auto name=out->remaining(q(row,8));
   if(name.empty())return {};auto end=std::find(name.begin(),name.begin()+std::min(name.size(),size_t(256)),uint8_t(0));
   if(end==name.begin()+std::min(name.size(),size_t(256)))return {};
   auto payload=q(row,32);auto bytes=out->remaining(payload);if(w(row,16)&&w(row,20)&&bytes.empty())return {};
   out->settings_.push_back({std::string_view(reinterpret_cast<const char*>(name.data()),size_t(end-name.begin())),w(row,16),w(row,20),bytes,payload});
  }
  // Reject unsupported active extension records and malformed payloads now.
  std::vector<uint8_t>context(NativeAfContextInitialize::Size);
  if(!NativeAfRuntimeSettings::apply(context,out->settings_))return {};
  return out;
 }
 bool intersects(uint64_t token,size_t n)const{
  if(!token||!n||token>UINT64_MAX-n)return true;auto it=regions_.lower_bound(token);
  if(it!=regions_.end()&&it->first<token+n)return true;
  if(it!=regions_.begin()){--it;if(it->first+it->second.size()>token)return true;}return false;
 }
 R descriptor()const{return read(selected_,424);}
 R positionPairs()const{auto a=read(q(descriptor(),120),168);return read(q(a,160),96);}
 std::span<const NativeAfRuntimeSettings::Record>settings()const{return settings_;}
 size_t regionCount()const{return regions_.size();}
 const auto&registry()const{return regions_;}
};
}

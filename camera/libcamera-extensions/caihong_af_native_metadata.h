/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <span>
namespace libcamera::caihong {
/* Private QCAF vendor payload transported through standard META_CAPTURE.
 * This is measurement ownership/association, not an autofocus algorithm.
 * Version1 supports only the qualified fixed original video4x3 configuration.
 */
struct NativeCafMetadata {
 uint64_t epoch, statistics, sourceNs, completedNs;
 uint32_t sourceSequence, sof, dropped, imageBefore;
 std::array<uint64_t,48> words;
 static uint32_t le32(std::span<const uint8_t>b,size_t at) {
  uint32_t n=0;for(unsigned i=0;i<4;i++)n|=uint32_t(b[at+i])<<(8*i);return n;
 }
 static uint64_t le64(std::span<const uint8_t>b,size_t at) {
  return uint64_t(le32(b,at))|(uint64_t(le32(b,at+4))<<32);
 }
 static std::optional<NativeCafMetadata> parse(std::span<const uint8_t>b) {
  constexpr std::array<uint8_t,8> magic={'Q','C','A','F','0','0','0','1'};
  if(b.size()!=512)return {};
  for(size_t i=0;i<magic.size();i++)if(b[i]!=magic[i])return {};
  if(le32(b,8)!=1||le32(b,12)!=512||le32(b,56)!=4160||le32(b,60)!=2336||
     le32(b,64)!=4||le32(b,68)!=3||le32(b,72)!=384||le32(b,80)!=1||le32(b,84)!=1)return {};
  for(size_t at=92;at<128;at+=4)if(le32(b,at))return {};
  NativeCafMetadata p{le64(b,16),le64(b,24),le64(b,32),le64(b,40),
   le32(b,48),le32(b,52),le32(b,76),le32(b,88),{}};
  if(!p.epoch||!p.statistics||!p.sof||!p.sourceNs||p.sourceNs>=p.completedNs)return {};
  for(size_t i=0;i<p.words.size();i++)p.words[i]=le64(b,128+8*i);
  return p;
 }
};
struct NativeCafMetadataJoiner {
 enum class Error { None, Format, Loss, Epoch, Order, Capacity };
 struct Source {uint32_t hardware,normalized;uint64_t eventNs;};
 struct Bound {uint64_t session;NativeCafMetadata packet;Source source;uint32_t missedContexts;};
 void reset(uint64_t session,uint64_t notBeforeNs) {
  session_=session;notBeforeNs_=notBeforeNs;packets_.clear();sources_.clear();sourceOrder_.clear();
  lastPacket_.reset();lastSource_.reset();lastDelivered_.reset();
 }
 Error ingest(std::span<const uint8_t>bytes) {
  if(!session_)return Error::Order;
  auto p=NativeCafMetadata::parse(bytes);if(!p)return Error::Format;
  if(p->sourceNs<notBeforeNs_)return Error::Order;
  if(p->dropped)return Error::Loss;
  if(lastPacket_) {
   const auto&old=*lastPacket_;
   if(p->epoch!=old.epoch)return Error::Epoch;
   if(p->statistics!=old.statistics+1||p->sof!=old.sof+1||
      p->sourceSequence!=uint32_t(old.sourceSequence+1)||
      p->sourceNs<=old.sourceNs||p->completedNs<=old.completedNs)return Error::Order;
  }
  if(packets_.size()>=32)return Error::Capacity;
  if(packets_.contains(p->sourceSequence))return Error::Order;
  packets_.emplace(p->sourceSequence,*p);lastPacket_=*p;return Error::None;
 }
 bool observeSource(Source source) {
  if(!session_||!source.eventNs||source.eventNs<notBeforeNs_||sources_.contains(source.hardware))return false;
  if(lastSource_) {
   uint32_t delta=source.hardware-lastSource_->hardware;
   if(!delta||delta>64||source.normalized-lastSource_->normalized!=delta||
      source.eventNs<=lastSource_->eventNs)return false;
  }
  if(sourceOrder_.size()==64){sources_.erase(sourceOrder_.front());sourceOrder_.pop_front();}
  sources_.emplace(source.hardware,source);sourceOrder_.push_back(source.hardware);lastSource_=source;return true;
 }
 std::optional<Bound> take(uint32_t normalized) {
  auto source=sources_.end();
  for(auto it=sources_.begin();it!=sources_.end();++it)
   if(it->second.normalized==normalized){source=it;break;}
  if(source==sources_.end())return {};
  auto packet=packets_.find(source->first);if(packet==packets_.end())return {};
  if(source->second.eventNs<packet->second.sourceNs||source->second.eventNs>=packet->second.completedNs)return {};
  uint32_t delta=lastDelivered_?source->second.normalized-lastDelivered_->normalized:1;
  if(!delta||delta>64)return {};
  Bound out{session_,packet->second,source->second,delta-1};
  /* Earlier startup/warmup measurements have no usable image/source context.
   * Once a later image is delivered they can never become current AF input.
   */
  for(auto it=packets_.begin();it!=packets_.end();) {
   uint32_t age=source->first-it->first;
   if(age<0x80000000u)it=packets_.erase(it);else ++it;
  }
  lastDelivered_=out.source;return out;
 }
 size_t pending()const{return packets_.size();}
 uint64_t session()const{return session_;}
private:
 uint64_t session_=0,notBeforeNs_=0;
 std::map<uint32_t,NativeCafMetadata> packets_;
 std::map<uint32_t,Source> sources_;
 std::deque<uint32_t> sourceOrder_;
 std::optional<NativeCafMetadata> lastPacket_;
 std::optional<Source> lastSource_,lastDelivered_;
};
} // namespace libcamera::caihong

/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_tuning_owner.h"
namespace libcamera::caihong {
/* Bounded portable storage for parsed OEM tuning INPUT regions. No Android
 * executable, AF runtime object or native host pointer is stored/loaded.
 * All integers are little endian.40Bheader:magic8,version4,mode8,selected8,
 * count4,totalInputBytes8; repeated(token8,size4,data),thenCRC32IEEE4.
 * CRC detects accidental corruption; it does not authenticate a tuning source.
 */
struct NativeAfTuningArchive {
 using R=std::span<const uint8_t>;
 static uint32_t crc32(R b){uint32_t crc=~uint32_t(0);for(auto v:b){crc^=v;for(unsigned i=0;i<8;++i)crc=(crc>>1)^(uint32_t(0)-(crc&1u)&0xedb88320u);}return ~crc;}
 static uint64_t integer(R b,size_t at,size_t n){uint64_t v=0;for(size_t i=0;i<n;++i)v|=uint64_t(b[at+i])<<(8*i);return v;}
 static std::unique_ptr<NativeAfTuningOwner>load(R archive,const std::array<uint8_t,7>&mode){
  constexpr std::array<uint8_t,8>magic{'C','A','F','T','U','N','1',0};
  if(archive.size()<44||archive.size()>64*1024*1024+8192*12+44||!std::equal(magic.begin(),magic.end(),archive.begin())||
     integer(archive,8,4)!=1||archive[19]||!std::equal(mode.begin(),mode.end(),archive.begin()+12))return {};
  if(crc32(archive.first(archive.size()-4))!=integer(archive,archive.size()-4,4))return {};
  auto selected=integer(archive,20,8),count=integer(archive,28,4),total=integer(archive,32,8);
  if(!count||count>8192||total>64*1024*1024)return {};
  size_t at=40,consumed=0;std::vector<NativeAfTuningOwner::Input>inputs;inputs.reserve(size_t(count));
  for(size_t i=0;i<count;++i){
   if(archive.size()-4-at<12)return {};auto token=integer(archive,at,8),size=integer(archive,at+8,4);at+=12;
   if(!size||size>archive.size()-4-at||size>total-consumed)return {};
   inputs.push_back({token,archive.subspan(at,size_t(size))});at+=size_t(size);consumed+=size_t(size);
  }
  if(at!=archive.size()-4||consumed!=total)return {};
  return NativeAfTuningOwner::create(inputs,selected);
 }
};
}

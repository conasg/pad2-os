/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>
namespace libcamera::caihong {
/* Original inner HC9a360/fine96930/producerad78c construction writes.
 * Reserved bytes survive. Two uninitialized original stack words are explicit
 * ambient inputs, not tuning. Fresh owned startup uses zero for these words;
 * incoming per-frame input later overwrites the HC/fine128-byte input prefix.
 * Producer copies the same two words into previous/current input storage.
 */
struct NativeInnerAfInitialize {
 static_assert(std::endian::native==std::endian::little);
 enum class Object {HillClimb,Fine,Producer};
 struct InputResidue {uint32_t at80=0,at100=0;};
 template<class T>static void put(std::span<uint8_t>b,size_t at,T value){std::memcpy(b.data()+at,&value,sizeof value);}
 static bool initialize(Object object,std::span<uint8_t>b,InputResidue residue){
  size_t size=object==Object::HillClimb?2008:object==Object::Fine?1400:object==Object::Producer?15080:0;
  if(!size||b.size()!=size)return false;
  std::array<std::array<size_t,2>,5>ranges{};size_t count=0;
  if(object==Object::HillClimb){ranges[0]={1865,3};ranges[1]={1996,4};count=2;}
  else if(object==Object::Fine){ranges[0]={1396,4};count=1;}
  else {ranges={{{4,4},{20,4},{14740,4},{14876,4},{15012,4}}};count=5;}
  std::array<uint8_t,20>reserved{};size_t cursor=0;
  for(size_t i=0;i<count;++i)for(size_t j=0;j<ranges[i][1];++j)reserved[cursor++]=b[ranges[i][0]+j];
  std::memset(b.data(),0,b.size());cursor=0;
  for(size_t i=0;i<count;++i)for(size_t j=0;j<ranges[i][1];++j)b[ranges[i][0]+j]=reserved[cursor++];
  if(object==Object::HillClimb){for(size_t at:{140u,196u,200u,204u,1976u})put(b,at,UINT32_MAX);put(b,1056,uint32_t(0x7f7fffff));}
  if(object==Object::Producer){for(size_t at:{14720u,15048u,15052u})put(b,at,UINT32_MAX);for(size_t at:{14824u,14960u})put(b,at,residue.at80);for(size_t at:{14844u,14980u})put(b,at,residue.at100);}
  else {put(b,80,residue.at80);put(b,100,residue.at100);}
  return true;
 }
 /* Original CAF parenta8a14 binds three allocated children; a87ec links HC's
  * HSF handle. Tokens are opaque. Owning runtime validates region lifetimes.
  */
 static bool bind(std::span<uint8_t>caf,std::span<uint8_t>hc,uint64_t hillClimb,uint64_t fine,uint64_t producer){
  if(caf.size()!=32||hc.size()!=2008||!hillClimb||!fine||!producer||hillClimb==fine||fine==producer||hillClimb==producer)return false;
  caf[0]=0;put(caf,8,hillClimb);put(caf,16,fine);put(caf,24,producer);put(hc,2000,producer);return true;
 }
};
} // namespace libcamera::caihong

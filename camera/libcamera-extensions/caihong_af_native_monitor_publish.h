/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
namespace libcamera::caihong {
/* Original libAF scene-AEC/motion/ROI publishers. The pointed-to descriptors
 * are supplied separately by a bounds-checked owner; pointer tokens in the
 * original context are never callable/dereferenced here. No scene statistic,
 * platform units, motion algorithm or ROI-selection policy is inferred. */
struct NativeMonitorPublish {
 using Bytes=std::span<uint8_t>;using Read=std::span<const uint8_t>;
 static constexpr size_t ContextSize=0x13bc40, SceneSize=0x8f4,
                             MotionSize=0x2a4, RoiSize=0x2b68;
 static uint32_t word(Read s,size_t at){uint32_t v=0;for(size_t i=0;i<4;++i)v|=uint32_t(s[at+i])<<(8*i);return v;}
 static void set(Bytes s,size_t at,uint32_t v){for(size_t i=0;i<4;++i)s[at+i]=uint8_t(v>>(8*i));}
 static bool reset(Bytes scene){if(scene.size()<SceneSize)return false;set(scene,0x8e0,1);return true;}
 // c0a58: update shared AEC payload, then snapshot input/config into scene state.
 static bool prepare(Bytes scene,Bytes context,Read config){
  if(scene.size()<SceneSize||context.size()<ContextSize||config.size()<44)return false;
  if(static_cast<int32_t>(word(context,0x33d8))<=3){set(context,0xde0,0);for(size_t i=0;i<8;++i)context[0xde8+i]=0;}
  std::copy_n(context.begin()+0xdc8,96,scene.begin()+0x880);
  if(word(context,0x3474)==4)set(scene,0x8e0,1);
  set(scene,0x8e4,word(config,32));set(scene,0x8e8,word(context,36));
  set(scene,0x8f0,word(config,word(context,36)?40:36));return true;
 }
 // c09e4: 12 bytes are {mean, SAD-to-previous, SAD-to-reference}.
 static bool aec(Bytes scene,Bytes context,Read config){
  if(scene.size()<SceneSize||context.size()<ContextSize||config.size()<76)return false;
  std::copy_n(scene.begin(),12,context.begin()+0x13b0f8);
  if(word(config,72)&&(word(context,68)==2||word(context,0xe48)==1))set(scene,0x8ec,0x100000);
  return true;
 }
 // cd724: publish opaque enabled/vector/statistic packet without reinterpretation.
 static bool motion(Read source,Bytes context){
  if(source.size()<MotionSize||context.size()<ContextSize)return false;
  std::copy_n(source.begin()+0x290,20,context.begin()+0x13b1c8);return true;
 }
 // cde40: full 2616-byte ROI packet, then clear transient shared/source arrays.
 static bool roi(Bytes source,Bytes context){
  if(source.size()<RoiSize||context.size()<ContextSize)return false;
  std::copy_n(source.begin()+0x2130,2616,context.begin()+0x13b208);
  std::fill_n(context.begin()+0x22b0,3272,0);std::fill_n(source.begin()+0x2148,2592,0);return true;
 }
};
}

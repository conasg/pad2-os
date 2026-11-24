/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <span>
namespace libcamera::caihong {
/* Original monitor reset writes. Reserved bytes, thresholds, last values and
 * last-used frame stamps survive exactly where the original preserves them.
 * Byte adapters are little-endian, matching the original ARM64 data layout. */
struct NativeFocusResets {
 using Bytes=std::span<uint8_t>;
 template<class T>static T read(Bytes b,size_t offset){T value;std::memcpy(&value,b.data()+offset,sizeof(value));return value;}
 template<class T>static void write(Bytes b,size_t offset,T value){std::memcpy(b.data()+offset,&value,sizeof(value));}
 static void zero(Bytes b,size_t offset,size_t size){std::memset(b.data()+offset,0,size);}
 static bool validFilter(Bytes b,size_t at){return at<=b.size()&&b.size()-at>=96&&read<uint32_t>(b,at+84)>=1&&read<uint32_t>(b,at+84)<=10;}
 static void rearm(Bytes b,size_t at){uint32_t count=read<uint32_t>(b,at+84);write(b,at,uint32_t(0));write(b,at+4,uint32_t(1));zero(b,at+8,8);write(b,at+20,uint32_t(0));write(b,at+92,uint32_t(0));zero(b,at+24,4*count);}
 static bool depth(Bytes b){if(b.size()<1360)return false;for(size_t at:{1040u,1136u,1232u})if(!validFilter(b,at))return false;zero(b,0,1032);zero(b,1032,8);write(b,1328,uint16_t(0));zero(b,1332,12);for(size_t at:{1136u,1040u,1232u})rearm(b,at);return true;}
 static bool tof(Bytes b){if(b.size()<432)return false;for(size_t at:{24u,120u,216u})if(!validFilter(b,at))return false;zero(b,0,6);zero(b,8,16);zero(b,312,100);zero(b,412,8);write(b,420,uint16_t(0));for(size_t at:{24u,120u,216u})rearm(b,at);return true;}
 static bool aec(Bytes b){if(b.size()<216||!validFilter(b,24)||!validFilter(b,120))return false;zero(b,0,24);rearm(b,24);rearm(b,120);return true;}
 static bool motion(Bytes b){if(b.size()<228||!validFilter(b,0)||!validFilter(b,96))return false;zero(b,192,36);rearm(b,0);rearm(b,96);return true;}
 static bool roi(Bytes b){if(b.size()<76)return false;write(b,36,read<uint32_t>(b,0));zero(b,0,36);b[40]=0;zero(b,44,8);zero(b,68,8);return true;}
 static bool depthMonitor(Bytes b){if(b.size()<1832||!depth(b.subspan(40))||!tof(b.subspan(1400)))return false;zero(b,0,20);write(b,1828,uint32_t(0));return true;}
 static bool commonMonitor(Bytes b){if(b.size()<544||!aec(b.subspan(24))||!motion(b.subspan(240))||!roi(b.subspan(468)))return false;return true;}
};
} // namespace libcamera::caihong

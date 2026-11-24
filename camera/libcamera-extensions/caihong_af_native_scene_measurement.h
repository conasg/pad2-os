/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_monitor_publish.h"
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
namespace libcamera::caihong {
/* Original c0af4 data_manager_aec.cpp. Exact 16x16 source/central8x8
 * normalization and native reduction order. Scratch allocation contents outside
 * that center are caller-owned inputs, not presumed Android-initialized bytes.
 * Build with fp-contract=off; no fast-math/reassociation. */
struct NativeSceneMeasurement {
 using P=NativeMonitorPublish;
 static float get(P::Read s,size_t at){return std::bit_cast<float>(P::word(s,at));}
 static void put(P::Bytes s,size_t at,float f){P::set(s,at,std::bit_cast<uint32_t>(f));}
 template<class Value>static float reduce(unsigned lo,unsigned hi,Value value){
  float sum=0;
  for(unsigned row=lo;row<hi;++row){
   unsigned col=lo,width=hi-lo;
   if(width>=8){
    std::array<float,4>a{sum,0,0,0},b{};
    for(unsigned k=0;k<(width&~7u);k+=8){
     for(unsigned lane=0;lane<4;++lane){a[lane]=value(row,col+k+lane)+a[lane];b[lane]=value(row,col+k+lane+4)+b[lane];}
    }
    std::array<float,4>c{};for(unsigned j=0;j<4;++j)c[j]=b[j]+a[j];
    sum=(c[0]+c[1])+(c[2]+c[3]);col+=width&~7u;
   }
   for(;col<hi;++col)sum=value(row,col)+sum;
  }
  return sum;
 }
 static bool process(P::Bytes scene,std::span<const float>luma,P::Bytes scratch){
  if(scene.size()<P::SceneSize)return false;
  uint64_t token=uint64_t(P::word(scene,0x8a0))|uint64_t(P::word(scene,0x8a4))<<32;
  if(P::word(scene,0x898)!=256||!token)return true; // original logs and no-ops
  if(luma.size()!=256||scratch.size()!=1024)return false;
  // c0c34/c0c40 override the published range on every valid calculation.
  constexpr unsigned lo=4,hi=12;
  float sum=0;
  for(unsigned i=0;i<256;i+=16){
   float s0=luma[i]+sum,s2=luma[i+1]+luma[i+2];
   float s4=luma[i+3]+luma[i+4],s5=luma[i+6]+luma[i+7];
   s0=s0+s2;float s1=luma[i+10]+luma[i+11];s2=s4+luma[i+5];
   float s3=s5+luma[i+8];s0=s0+s2;s2=s3+luma[i+9];
   s1=s1+luma[i+12];s0=s0+s2;s1=s1+luma[i+13];s1=s1+luma[i+14];
   s0=s0+s1;sum=luma[i+15]+s0;
  }
  float average=sum*0.00390625f;P::set(scene,0x8ec,0x000c0004);
  if(!(average>=1.0f)){
   for(unsigned r=4;r<12;++r)for(unsigned c=4;c<12;++c)put(scratch,(r*16+c)*4,0);
  }else{
   float scale=P::word(scene,0x884)>P::word(scene,0x8f0)?average:60.0f;
   float inverse=1.0f/sum;
   for(unsigned r=4;r<12;++r)for(unsigned c=4;c<12;++c){float f=luma[r*16+c]*scale;f=f*256.0f;f=f*inverse;put(scratch,(r*16+c)*4,f);}
  }
  if(P::word(scene,0x8e0)){std::copy_n(scratch.begin(),1024,scene.begin()+0x80);P::set(scene,0x8e0,0);}
  float mean=reduce(lo,hi,[&](unsigned r,unsigned c){return get(scratch,(r*16+c)*4);})*0.015625f;
  float sad=reduce(lo,hi,[&](unsigned r,unsigned c){size_t at=(r*16+c)*4;return std::fabs(get(scratch,at)-get(scene,0x480+at));})*0.015625f;
  float sadr=reduce(lo,hi,[&](unsigned r,unsigned c){size_t at=(r*16+c)*4;return std::fabs(get(scratch,at)-get(scene,0x80+at));})*0.015625f;
  std::copy_n(scratch.begin(),1024,scene.begin()+0x480);put(scene,0,mean);put(scene,4,sad);put(scene,8,sadr);return true;
 }
};
}

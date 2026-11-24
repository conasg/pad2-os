/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_context_initialize.h"
namespace libcamera::caihong {
/* Original88C20PD520,94464TOF96and8F6F0combined424constructor outputs.
 * Vtable identity is an opaque token (never called by portable code). Child
 * tokens/manager/context belong to an owning runtime. Reserved bytes survive.
 * Combined initialization includes the original context+1392publication.
 */
struct NativePrimaryAfInitialize {
 using B=std::span<uint8_t>;
 template<class T>static void put(B b,size_t at,T v){std::memcpy(b.data()+at,&v,sizeof(v));}
 static bool pd(B b,uint64_t vtable,uint64_t manager){
  if(b.size()!=520||!vtable)return false;
  put(b,96,manager);put(b,16,uint64_t(0));b[24]=0;put(b,0,vtable);put(b,28,uint64_t(0));b[36]=0;put(b,40,uint64_t(0));put(b,48,uint64_t(0));put(b,112,uint32_t(0));
  constexpr char name[]="FacePDTarget";std::copy_n(name,sizeof(name),b.begin()+332);std::fill_n(b.begin()+432,84,0);return true;
 }
 static bool tof(B b,uint64_t vtable,uint64_t manager){
  if(b.size()!=96||!vtable)return false;
  put(b,24,uint64_t(0));b[32]=0;put(b,36,uint64_t(0));put(b,0,vtable);put(b,8,manager);b[44]=0;put(b,48,uint64_t(0));put(b,56,uint64_t(0));return true;
 }
 /* Original89170/9492C/90368virtual slot16 startup resets. These differ
  * from the narrower8920Chistory reset used later in the frame runtime.
  */
 static bool resetPd(B b){
  if(b.size()!=520)return false;
  put(b,8,uint32_t(0));put(b,12,uint32_t(0));std::fill_n(b.begin()+56,40,0);put(b,104,uint64_t(0));put(b,116,uint64_t(0));put(b,124,uint32_t(0));put(b,48,uint32_t(4));b[328]=0;std::fill_n(b.begin()+168,160,0);
  for(size_t at:{184u,208u,232u,256u,280u})b[at]=0xff;return true;
 }
 static bool resetTof(B b){
  if(b.size()!=96)return false;
  put(b,16,uint64_t(0));put(b,64,uint64_t(0));put(b,72,uint32_t(0));put(b,56,uint32_t(4));put(b,80,uint64_t(0));put(b,88,UINT32_MAX);return true;
 }
 static bool resetCombined(B b,B context,B pdChild,B tofChild){
  if(b.size()!=424||context.size()!=NativeAfContextInitialize::Size||pdChild.size()!=520||tofChild.size()!=96)return false;
  std::fill_n(b.begin()+48,40,0);resetPd(pdChild);resetTof(tofChild);
  for(size_t at:{172u,180u,188u,200u,212u,220u})put(b,at,uint64_t(0));
  for(size_t at:{8u,228u,316u,416u})put(b,at,uint32_t(0));put(b,208,UINT32_MAX);put(context,1392,uint32_t(1));return true;
 }
 static bool combined(B b,B context,uint64_t vtable,uint64_t manager,uint64_t pdToken,uint64_t tofToken){
  if(b.size()!=424||context.size()!=NativeAfContextInitialize::Size||!vtable||!manager||!pdToken||!tofToken||pdToken==tofToken)return false;
  // Exact zero stores from8F6F0, with redundant overlaps coalesced only where
  // final bytes agree. Other ambient bytes are intentionally preserved.
  constexpr std::array<std::array<size_t,2>,38>ranges{{{60,8},{68,1},{100,8},{108,1},{140,8},{148,1},{244,1},{236,8},{248,8},{256,1},{288,8},{308,8},{296,1},{300,8},{24,8},{56,1},{48,40},{96,1},{88,8},{136,1},{120,16},{112,8},{168,4},{152,16},{268,16},{284,1},{260,8},{320,96},{180,8},{172,8},{188,8},{200,8},{8,4},{316,4},{220,8},{212,8},{228,4},{416,4}}};
  for(auto r:ranges)std::fill_n(b.begin()+r[0],r[1],0);
  put(b,0,vtable);put(b,16,manager);put(b,32,pdToken);put(b,40,tofToken);put(b,208,UINT32_MAX);put(context,1392,uint32_t(1));return true;
 }
};
}

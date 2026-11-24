/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_tuning_bind.h"
#include "caihong_af_native_runtime_settings.h"
#include "caihong_af_native_control_initialize.h"
#include "caihong_af_native_cold_start.h"
#include <memory>
#include <vector>
namespace libcamera::caihong {
/* Camera-local context and eleven buffer owners. Tokens are logical region
 * identities supplied by the bounds-checked runtime; no Android code/state is
 * imported. Selected tuning tokens remain borrowed from a longer-lived tuning
 * owner. Nothing is exposed if any startup stage rejects the input.
 * Main manager/outer initialization and platform inputs remain separate.
 */
class NativeAfContextOwner {
 using Init=NativeAfContextInitialize;
 std::vector<uint8_t>context_;
 std::array<std::vector<uint8_t>,11>buffers_;
 std::array<uint64_t,11>tokens_{};
 NativeAfContextOwner():context_(Init::Size){for(size_t i=0;i<11;++i)buffers_[i].resize(i==10?280:800);}
public:
 static std::unique_ptr<NativeAfContextOwner> create(const std::array<uint64_t,11>&tokens,
    std::span<const uint8_t>descriptor,std::span<const NativeAfRuntimeSettings::Record>settings){
  auto result=std::unique_ptr<NativeAfContextOwner>(new NativeAfContextOwner);
  std::array<std::span<uint8_t>,11>buffers;for(size_t i=0;i<11;++i)buffers[i]=result->buffers_[i];
  if(!Init::fresh(result->context_,tokens,buffers)||!NativeAfTuningBind::selected(result->context_,descriptor)||!NativeAfRuntimeSettings::apply(result->context_,settings))return {};
  result->tokens_=tokens;return result;
 }
 /* Context output of original53E64 after control/property/temperature and
  * cache-absent focus setup. Parent/manager object ownership remains separate.
  * Caller supplies the selected default position; no lens command is issued.
  */
 static std::unique_ptr<NativeAfContextOwner> createConfigured(const std::array<uint64_t,11>&tokens,
    std::span<const uint8_t>descriptor,std::span<const NativeAfRuntimeSettings::Record>settings,
    std::span<const uint8_t>init,uint32_t defaultPosition,std::array<int32_t,3>properties={}){
  if(init.size()<176)return {};
  auto result=create(tokens,descriptor,settings);if(!result)return {};
  if(!NativeAfControlInitialize::control(result->context_,init)||
     !NativeAfControlInitialize::properties(result->context_,properties[0],properties[1],properties[2])||
     !NativeAfControlInitialize::temperature(result->context_,init.subspan(64,88))||
     !NativeAfColdStart::initialize(result->context_,defaultPosition))return {};
  // Original53E64 sets HAF+5904 to0x100000000, then copies its high word
  // (HAF+5908 ==1) to context+16 at5457C.
  NativeAfContextInitialize::put(result->context_,16,uint32_t(1));return result;
 }
 std::span<const uint8_t> context()const{return context_;}
 std::span<const uint8_t> buffer(size_t index)const{return index<11?std::span<const uint8_t>(buffers_[index]):std::span<const uint8_t>{};}
 uint64_t token(size_t index)const{return index<11?tokens_[index]:0;}
};
}

/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_tuning_bind.h"
#include "caihong_af_native_aec_input.h"
#include "caihong_af_native_crop_range.h"
#include "caihong_af_native_temperature.h"
namespace libcamera::caihong {
/* Original SetPara2C120 cases0/3/4/5/6/11/12/13/14/15/19/20/23/24/27/28/30/31 plus complete common tail.
 * Debug logging disabled. No interpreted camera units or lens commands.
 * Other parameter kinds reject before mutation until their complete publishers
 * are connected. Original32-bit unsigned ROI boundary sums intentionally wrap.
 */
struct NativeAfControlProtocol {
 using B=std::span<uint8_t>;using R=std::span<const uint8_t>;
 static uint32_t word(R b,size_t at){uint32_t v;std::memcpy(&v,b.data()+at,4);return v;}
 template<class T>static void put(B b,size_t at,T v){std::memcpy(b.data()+at,&v,sizeof(v));}
 static bool set(B manager,B context,uint32_t kind,R input){
  size_t need=kind==0?2:kind==3?20:kind==4?48:kind==5?64:kind==6?4:kind==11?112:(kind==14||kind==15)?20:(kind==20||kind==27)?8:(kind==23||kind==24||kind==28)?4:kind==30?4:kind==31?16:0;
  if(!need||input.size()!=need||manager.size()!=22608||context.size()!=NativeAfContextInitialize::Size||
     NativeAfTuningBind::overlap(manager,context)||NativeAfTuningBind::overlap(manager,input)||NativeAfTuningBind::overlap(context,input))return false;
  if(kind==0){uint16_t n;std::memcpy(&n,input.data(),2);put(context,84,uint16_t(std::clamp(unsigned(n),1u,200u)));}
  else if(kind==20){std::copy_n(input.begin(),8,manager.begin());std::copy_n(input.begin(),8,context.begin()+12672);}
  else if(kind==5){
   put(manager,22588,uint32_t(word(input,8)!=word(context,12616)));
   std::copy(input.begin(),input.end(),context.begin()+12608);
   auto f=[&](size_t at){return std::bit_cast<float>(word(input,at));};
   float coc=f(48)+f(48),distance=0.0f;
   if(coc>0.0f)distance=((f(40)*f(40))*1000.0f)/(coc*f(44));
   uint32_t value=uint32_t(NativeAfInteger::signed32(distance));
   for(size_t at:{size_t(40),size_t(44),size_t(48)})put(manager,21440+at+100,word(input,at));
   put(manager,21480,value);put(manager,21484,uint32_t(value*2u));
   if(word(manager,21536)==10)put(manager,21568,value);
   if(word(manager,21540)==10)put(manager,21572,value);
   put(manager,19680,word(input,20));put(manager,19684,word(input,16));
  }
  else{size_t at=kind==3?12500:kind==4?12560:kind==6?56:kind==11?2720:kind==14?3508:kind==15?3488:kind==23?12904:kind==24?12908:kind==27?12912:kind==28?12920:kind==30?13264:12744;std::copy(input.begin(),input.end(),context.begin()+at);}
  tail(manager,context);return true;
 }
 static bool publishGyro(B manager,B context,B input){
  if(manager.size()!=22608||context.size()!=NativeAfContextInitialize::Size||input.size()!=656||
     NativeAfTuningBind::overlap(manager,context)||NativeAfTuningBind::overlap(manager,input)||NativeAfTuningBind::overlap(context,input))return false;
  float x=std::bit_cast<float>(word(input,8)),y=std::bit_cast<float>(word(input,136)),z=std::bit_cast<float>(word(input,264));
  float norm=x*x;norm=std::fma(y,y,norm);norm=std::fma(z,z,norm);norm=std::sqrt(norm);
  put(input,392,std::bit_cast<uint32_t>(norm));std::copy(input.begin(),input.end(),context.begin()+2832);
  tail(manager,context);return true;
 }
 static bool publishFocusMode(B manager,B context,R input,R auxiliary,R temperatureTable){
  using T=NativeAfTemperature;
  if(manager.size()!=22608||context.size()!=NativeAfContextInitialize::Size||input.size()!=4||auxiliary.size()<136||
     NativeAfTuningBind::overlap(manager,context)||NativeAfTuningBind::overlap(manager,input)||NativeAfTuningBind::overlap(context,input)||
     NativeAfTuningBind::overlap(manager,auxiliary)||NativeAfTuningBind::overlap(context,auxiliary)||
     NativeAfTuningBind::overlap(manager,temperatureTable)||NativeAfTuningBind::overlap(context,temperatureTable))return false;
  auto half=[&](R b,size_t at){int16_t v;std::memcpy(&v,b.data()+at,2);return v;};
  uint32_t low=word(auxiliary,124),high=word(auxiliary,128),position=word(auxiliary,132);
  if(word(context,1408)&&word(context,1272))position=uint32_t(int32_t(half(context,1276)));
  T::State state{uint16_t(half(manager,22592)),half(manager,22594)};
  bool enabled=word(context,792)&&!word(context,216);
  if(enabled){
   T::Configuration config{half(context,796),half(context,798),half(context,800)};
   T::Frame frame{half(context,12592),half(context,12644),position};
   int16_t temperature=config.useLensTemperature==1?frame.lensTemperature:frame.sensorTemperature;
   std::array<T::Point,63>points{};size_t count=0;
   if(temperature>=config.minimum&&temperature<=config.maximum){
    if(temperatureTable.size()<4)return false;
    int32_t n=NativeAfInteger::signed32(std::bit_cast<float>(word(temperatureTable,0)));
    if(n<1||n>63||temperatureTable.size()<size_t(4+8*n))return false;count=size_t(n);
    for(size_t i=0;i<count;++i)points[i]={std::bit_cast<float>(word(temperatureTable,4+8*i)),std::bit_cast<float>(word(temperatureTable,8+8*i))};
    if(!T::valid({points.data(),count}))return false;
   }
   auto first=T::apply(state,frame,config,{points.data(),count});if(!first)return false;position=*first;
   frame.position=high;auto second=T::apply(state,frame,config,{points.data(),count});if(!second)return false;high=*second;
   int32_t v=std::bit_cast<int32_t>(high);int32_t limit=half(context,804);
   if(v<limit||(limit=half(context,802),v>limit))high=uint32_t(limit);
  }
  put(context,68,word(input,0));put(context,120,low);put(context,124,high);put(context,128,position);
  if(enabled){put(manager,22592,state.changes);put(manager,22594,state.previousOffset);}
  tail(manager,context);return true;
 }
 static bool publishAec(B manager,B context,B input){
  using A=NativeAecInput;
  if(manager.size()!=22608||context.size()!=NativeAfContextInitialize::Size||input.size()!=96||
     NativeAfTuningBind::overlap(manager,context)||NativeAfTuningBind::overlap(manager,input)||NativeAfTuningBind::overlap(context,input))return false;
  A::Payload payload;if(!A::decode(input,payload))return false;
  A::State state{};state.ledLatch=word(context,212);std::memcpy(&state.field326,context.data()+326,2);
  state.field28=word(context,28);state.field88=word(context,88);state.field32=word(context,32);
  if(!A::decode(context.subspan(3528,96),state.shared))return false;
  state.gainBits=word(manager,19688);state.luxBits=word(manager,19692);state.lumaBits=word(manager,19696);
  struct Backend {
   B context;
   bool invoke(A::Action action,A::State&s,uint32_t value){
    if(action==A::Action::Set31288)s.field28=value;
    else if(action==A::Action::Set31480)put(context,24,value);
    else if(action==A::Action::Set31678)put(context,20,value);
    else return false;
    return true;
   }
  }backend{context};
  if(!A::publish(state,payload,backend))return false;
  put(context,212,state.ledLatch);put(context,326,state.field326);put(context,28,state.field28);put(context,88,state.field88);put(context,32,state.field32);
  std::memcpy(context.data()+3528,state.shared.bytes.data(),96);
  put(manager,19688,state.gainBits);put(manager,19692,state.luxBits);put(manager,19696,state.lumaBits);
  std::memcpy(input.data(),payload.bytes.data(),96);tail(manager,context);return true;
 }
private:
 static void tail(B manager,B context){
  if(word(context,1244)&&word(context,3656)==1)put(context,128,word(context,1248));
  put(manager,64,uint32_t(word(context,244)!=0));put(manager,68,uint32_t(word(context,248)!=0));
  auto kind=word(context,3656);if((kind!=1&&kind!=3)||word(context,12920))return;
  size_t at=kind==1?3776:3732;
  auto x=word(context,at),y=word(context,at+4),width=word(context,at+8),height=word(context,at+12);
  auto cropX=word(context,148),cropY=word(context,152),cropWidth=word(context,156),cropHeight=word(context,160);
  if(x<cropX||y<cropY||uint32_t(x+width)>uint32_t(cropX+cropWidth)||uint32_t(y+height)>uint32_t(cropY+cropHeight))put(context,3656,uint32_t(0));
 }
};
}

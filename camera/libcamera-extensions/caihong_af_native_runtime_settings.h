/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_context_initialize.h"
#include <string_view>
#include <bit>
#include <cmath>
namespace libcamera::caihong {
/* Original39C34 selected extension-record writes. This bounded subset supports
 * all26records in the three extracted Cam0 descriptors. Unknown active names
 * reject; inactive/zero-count records no-op. No Android logging/global state.
 * Float-to-int domain is finite signed32 representable (native saturated/NaN
 * conversions are outside this API). A private1088B result commits atomically.
 */
struct NativeAfRuntimeSettings {
 struct Record {std::string_view name;uint32_t flag,count;std::span<const uint8_t>payload;uint64_t token;};
 static uint32_t word(std::span<const uint8_t>b,size_t at){uint32_t v;std::memcpy(&v,b.data()+at,4);return v;}
 template<class T>static void put(std::array<uint8_t,1088>&b,size_t offset,T v){std::memcpy(b.data()+offset-280,&v,sizeof(v));}
 static bool integer(std::span<const uint8_t>b,size_t at,int32_t&out){float f=std::bit_cast<float>(word(b,at));if(!std::isfinite(f)||double(f)<-2147483648.0||double(f)>=2147483648.0)return false;out=int32_t(f);return true;}
 static bool apply(std::span<uint8_t>context,std::span<const Record>records){
  if(context.size()!=NativeAfContextInitialize::Size||records.size()>512)return false;
  std::array<uint8_t,1088>scratch{};
  for(const auto&rec:records){
   if(!rec.flag||!rec.count||rec.name=="Extension feature")continue;
   int32_t v;
   if(rec.name=="multiCamSyncMode"){if(rec.flag!=1)continue;if(rec.payload.size()<4)return false;put(scratch,280,rec.flag);if(!integer(rec.payload,0,v))return false;put(scratch,284,uint32_t(v));continue;}
   if(rec.name=="movePercentTable"){if(rec.flag!=1)continue;put(scratch,288,rec.flag);put(scratch,296,rec.token);continue;}
   if(rec.name=="ROIFilterThres"){if(rec.flag!=1)continue;if(rec.payload.size()<16)return false;put(scratch,304,rec.flag);put(scratch,308,word(rec.payload,0));put(scratch,312,word(rec.payload,4));put(scratch,316,word(rec.payload,8));put(scratch,320,word(rec.payload,12));continue;}
   if(rec.name=="afStratSkip"){if(rec.payload.size()<4)return false;if(!integer(rec.payload,0,v))return false;put(scratch,324,uint16_t(v));continue;}
   if(rec.name=="RoiZoomScaleRatio"){if(rec.payload.size()<48)return false;put(scratch,356,rec.flag);put(scratch,360,word(rec.payload,0));put(scratch,364,word(rec.payload,4));put(scratch,368,word(rec.payload,8));put(scratch,372,word(rec.payload,12));put(scratch,376,word(rec.payload,16));put(scratch,380,word(rec.payload,20));put(scratch,384,word(rec.payload,24));put(scratch,388,word(rec.payload,28));put(scratch,392,word(rec.payload,32));put(scratch,396,word(rec.payload,36));put(scratch,400,word(rec.payload,40));put(scratch,404,word(rec.payload,44));continue;}
   if(rec.name=="TrackerMultiWindowsControl"){if(rec.payload.size()<32)return false;put(scratch,452,rec.flag);put(scratch,456,word(rec.payload,0));put(scratch,460,word(rec.payload,4));put(scratch,464,word(rec.payload,8));put(scratch,468,word(rec.payload,12));if(!integer(rec.payload,16,v))return false;put(scratch,472,uint32_t(v));if(!integer(rec.payload,20,v))return false;put(scratch,476,uint32_t(v));if(!integer(rec.payload,24,v))return false;put(scratch,480,uint32_t(v));if(!integer(rec.payload,28,v))return false;put(scratch,484,uint32_t(v));continue;}
   if(rec.name=="DefocusRatio"){if(rec.payload.size()<4)return false;put(scratch,488,rec.flag);put(scratch,492,word(rec.payload,0));continue;}
   if(rec.name=="TouchTOFCondition"){if(rec.payload.size()<8)return false;put(scratch,536,rec.flag);put(scratch,540,word(rec.payload,0));put(scratch,544,word(rec.payload,4));continue;}
   if(rec.name=="DepthFieldDetectFarRange"){if(rec.payload.size()<8)return false;put(scratch,548,rec.flag);put(scratch,552,word(rec.payload,0));put(scratch,556,word(rec.payload,4));continue;}
   if(rec.name=="SunSceneCombineWinNoConf"){if(rec.payload.size()<8)return false;put(scratch,632,rec.flag);if(!integer(rec.payload,0,v))return false;put(scratch,636,uint16_t(v));if(!integer(rec.payload,4,v))return false;put(scratch,638,uint16_t(v));continue;}
   if(rec.name=="ChangeCombineWinConfidence"){if(rec.payload.size()<8)return false;put(scratch,640,rec.flag);if(!integer(rec.payload,0,v))return false;put(scratch,646,uint16_t(v));if(!integer(rec.payload,4,v))return false;put(scratch,644,uint16_t(v));continue;}
   if(rec.name=="CloseMultiWinInHightLowLight"){if(rec.payload.size()<8)return false;put(scratch,648,rec.flag);if(!integer(rec.payload,0,v))return false;put(scratch,652,uint16_t(v));if(!integer(rec.payload,4,v))return false;put(scratch,654,uint16_t(v));continue;}
   if(rec.name=="MultiWinByPassConditionInVideo"){put(scratch,668,rec.flag);continue;}
   if(rec.name=="MultiWinValidNumThr"){if(rec.payload.size()<4)return false;put(scratch,756,rec.flag);if(!integer(rec.payload,0,v))return false;put(scratch,760,uint32_t(v));continue;}
   if(rec.name=="NearFarSceneLinearationThr"){if(rec.payload.size()<12)return false;put(scratch,772,rec.flag);if(!integer(rec.payload,0,v))return false;put(scratch,776,uint32_t(v));if(!integer(rec.payload,4,v))return false;put(scratch,780,uint32_t(v));if(!integer(rec.payload,8,v))return false;put(scratch,784,uint32_t(v));continue;}
   if(rec.name=="NearSceneDectet"){if(rec.payload.size()<8)return false;put(scratch,656,rec.flag);if(!integer(rec.payload,0,v))return false;put(scratch,660,uint32_t(v));if(!integer(rec.payload,4,v))return false;put(scratch,664,uint16_t(v));continue;}
   if(rec.name=="AdjustROIWithZoomRatio"){if(rec.payload.size()<4)return false;put(scratch,592,rec.flag);if(!integer(rec.payload,0,v))return false;put(scratch,596,uint32_t(v));continue;}
   if(rec.name=="ExtraLowLightFaceROI"){if(rec.payload.size()<20)return false;put(scratch,680,rec.flag);put(scratch,684,word(rec.payload,0));put(scratch,688,word(rec.payload,4));put(scratch,692,word(rec.payload,8));put(scratch,696,word(rec.payload,12));put(scratch,700,word(rec.payload,16));continue;}
   if(rec.name=="FaceSearchRange"){if(rec.payload.size()<24)return false;put(scratch,508,rec.flag);put(scratch,512,word(rec.payload,0));put(scratch,516,word(rec.payload,4));if(!integer(rec.payload,8,v))return false;put(scratch,520,uint32_t(v));if(!integer(rec.payload,12,v))return false;put(scratch,524,uint32_t(v));if(!integer(rec.payload,16,v))return false;put(scratch,528,uint32_t(v));if(!integer(rec.payload,20,v))return false;put(scratch,532,uint32_t(v));continue;}
   if(rec.name=="AllowMoreCAF2track"){if(rec.payload.size()<12)return false;put(scratch,740,rec.flag);if(!integer(rec.payload,0,v))return false;put(scratch,744,uint32_t(v));if(!integer(rec.payload,4,v))return false;put(scratch,748,uint32_t(v));if(!integer(rec.payload,8,v))return false;put(scratch,752,uint32_t(v));continue;}
   if(rec.name=="TouchROImultiDepthDetect"){if(rec.payload.size()<8)return false;put(scratch,1052,rec.flag);put(scratch,1056,word(rec.payload,0));put(scratch,1060,word(rec.payload,4));continue;}
   if(rec.name=="AdjustBigFaceWidthRatio"){if(rec.payload.size()<8)return false;put(scratch,616,rec.flag);put(scratch,620,word(rec.payload,0));if(!integer(rec.payload,4,v))return false;put(scratch,624,uint16_t(v));continue;}
   if(rec.name=="EnableFace3DRoll"){put(scratch,1108,rec.flag);continue;}
   if(rec.name=="PDMaxLimitDefocus"){if(rec.payload.size()<20)return false;put(scratch,1124,rec.flag);if(!integer(rec.payload,0,v))return false;put(scratch,1128,uint32_t(v));if(!integer(rec.payload,4,v))return false;put(scratch,1132,uint32_t(v));put(scratch,1136,word(rec.payload,8));if(!integer(rec.payload,12,v))return false;put(scratch,1140,uint32_t(v));put(scratch,1144,word(rec.payload,16));continue;}
   return false;
  }
  std::memcpy(context.data()+280,scratch.data(),scratch.size());return true;
 }
};
}

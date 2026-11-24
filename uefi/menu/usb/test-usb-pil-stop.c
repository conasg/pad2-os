#include <Uefi.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define CopyMem memcpy
#define CompareMem memcmp
static UINT8 Image[0x20000],Private[192],Expected[568];
static UINT8 *Config=Image+0x188b8,*Other=Image+0x188b8+568;
static unsigned Mode,Calls,ProxyCalls;
static VOID Pad2Message(CONST CHAR16 *Text){(void)Text;}
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;static EFI_TPL Tpl;
static EFI_TPL EFIAPI raiseTpl(EFI_TPL New){assert(New>=Tpl);EFI_TPL Old=Tpl;Tpl=New;return Old;}
static VOID EFIAPI restoreTpl(EFI_TPL New){assert(New<=Tpl);Tpl=New;}
static EFI_STATUS Pad2OsRange(VOID *P,UINTN N,UINTN Align,BOOLEAN Static){assert(Align==8);assert(Static==(P==Config||P==Other));if(Mode==1)return EFI_COMPROMISED_DATA;return (P==Config||P==Other)&&N==568||P==Private&&N==192?EFI_SUCCESS:EFI_COMPROMISED_DATA;}
static EFI_STATUS proxy(UINT32 Event){assert(Tpl==TPL_CALLBACK);ProxyCalls++;assert(Event==(ProxyCalls==1?8:16));return Mode==18||Mode==19&&Event==16?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS scm(UINT64 *Args,UINT64 *Results){assert(Tpl==TPL_CALLBACK&&Args[0]==1);for(unsigned i=1;i<10;i++)assert(!Args[i]);Calls++;if(Mode==2)return EFI_DEVICE_ERROR;Results[0]=Mode==3?0:1;Results[1]=Mode==20?1:0;return EFI_SUCCESS;}
static EFI_STATUS beginStop(VOID){assert(Tpl==TPL_CALLBACK);return Mode==22?EFI_DEVICE_ERROR:EFI_SUCCESS;}
#define PAD2_USB_PROXY_BEGIN_STOP(B) beginStop()
#define PAD2_USB_PROXY_STOP_CALL(P,E) proxy(E)
#define PAD2_USB_SCM_STOP_CALL(P,A,R) scm(A,R)
#ifdef PAD2_TEST_SCM_OBSERVER
#define PAD2_USB_SCM_ARM_RVA 1
#define PAD2_SCM_OBSERVER_H
static EFI_STATUS Pad2ScmObserverBegin(UINT8 *B,UINTN N){assert(B==Image&&N==sizeof(Image)&&Tpl==TPL_CALLBACK&&ProxyCalls==1&&!Calls);return Mode==26?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS Pad2ScmObserverEnd(UINT8 *B){assert(B==Image&&Tpl==TPL_CALLBACK&&Calls==1);return Mode==27?EFI_COMPROMISED_DATA:EFI_SUCCESS;}
#define CASE_LIMIT 28
#else
#define CASE_LIMIT 26
#endif
#ifdef PAD2_TEST_DSP_STOP
#define PAD2_DSP_STOP_HANDSHAKE 1
#undef CASE_LIMIT
#define CASE_LIMIT 28
static EFI_STATUS Pad2DspRequestStop(VOID){assert(Tpl==TPL_CALLBACK&&ProxyCalls==1&&!Calls);return Mode==26?EFI_TIMEOUT:Mode==27?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static VOID Pad2DspExplain(VOID){}
#endif
#include "Pad2UsbPilStop.h"
static void put32(VOID *P,UINT32 V){memcpy(P,&V,4);}
int main(void){unsigned cases=0;UINT64 Pil[7]={0x10005},Scm[8]={0x50002},Proxy[2]={0x10000};
 for(Mode=0;Mode<CASE_LIMIT;++Mode){memset(Image,0,sizeof(Image));memset(Config,0,568);memset(Other,0,568);memset(Private,0,sizeof(Private));
  Pil[2]=(UINTN)Image+0x1774;Pil[4]=(UINTN)Image+0x17b4;Pil[5]=(UINTN)Image+0x17d4;Pil[0]=0x10005;
  put32(Image+0x18494,1);put32(Image+0x1cfb8,2);put32(Config+8,2);put32(Config+236,1);put32(Private+44,1);
  UINT64 entry[]={(UINTN)Config,(UINTN)Private};memcpy(Image+0x18498,entry,16);memcpy(Expected,Config,568);Calls=ProxyCalls=0;Tpl=TPL_APPLICATION;Boot.RaiseTPL=raiseTpl;Boot.RestoreTPL=restoreTpl;
  Scm[7]=(UINTN)Image+0x2410;Proxy[1]=(UINTN)Image+0x1858;
  if(Mode==4)Pil[4]++;
  if(Mode==5)put32(Image+0x18494,33);
  if(Mode==6)put32(Image+0x18494,0);
  if(Mode==7){put32(Other+236,1);entry[0]=(UINTN)Other;memcpy(Image+0x18498+31*16,entry,16);}
  if(Mode==8)Config[257]=1;
  if(Mode==9)put32(Private+44,0);
  if(Mode==10)Config[0]=1;
  if(Mode==11){Config[372]=1;Expected[372]=1;}
  if(Mode==12){Config[436]=1;Expected[436]=1;}
  if(Mode==13){entry[0]=0;memcpy(Image+0x18498,entry,16);}
  if(Mode==14){entry[1]=0;memcpy(Image+0x18498,entry,16);}
  if(Mode==15)put32(Config+236,36);
  if(Mode==16)put32(Config+8,1);
  if(Mode==17)Scm[7]++;
  if(Mode==21)Tpl=TPL_CALLBACK;
  if(Mode==23)put32(Image+0x1cfb8,0);
  if(Mode==24)put32(Image+0x1cfb8,33);
  if(Mode==25){entry[0]=(UINTN)Expected;memcpy(Image+0x18498,entry,16);}
  EFI_STATUS S=Pad2UsbPilStop(Pil,Image,sizeof(Image),Expected,Scm,Image,sizeof(Image),Proxy,Image,sizeof(Image));
  assert((S==EFI_SUCCESS)==(Mode==0));
#ifdef PAD2_TEST_DSP_STOP
  assert(Calls==(Mode==0||Mode==2||Mode==3||Mode==19||Mode==20));
#else
  assert(Calls==(Mode==0||Mode==2||Mode==3||Mode==19||Mode==20||Mode==27));
#endif
  assert(Tpl==(Mode==21?TPL_CALLBACK:TPL_APPLICATION));
  UINT32 Running;memcpy(&Running,Private+44,4);if(Mode==0||Mode==19
#ifndef PAD2_TEST_DSP_STOP
    ||Mode==27
#endif
  )assert(!Running);else if(Calls)assert(Running==1);
  cases++;
 }
 printf("PASS: %u owned-PIL shutdown guard cases\n",cases);
}

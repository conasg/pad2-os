#include <Uefi.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define CopyMem memcpy
#define CompareMem memcmp
#define SetMem(P,N,V) memset((P),(V),(N))
#define MemoryFence() ((void)0)
static UINT32 Tx[128],Rx[128],Other[128];
static unsigned Mode,Signals,Waits,Allocations,Lookups;
static EFI_STATUS Pad2DspLookup(UINT32 Item,volatile UINT32 **P,UINTN *Bytes){
 Lookups++;*P=NULL;*Bytes=0;
 if(Item==429){if(Mode!=1)return EFI_NOT_FOUND;*P=Tx;*Bytes=340;return EFI_SUCCESS;}
 assert(Item==443);if(Mode==16)return EFI_NOT_FOUND;
 *P=Mode==12?Tx:Rx;*Bytes=Mode==10?339:340;
 if(Mode==11)*P=(VOID *)((UINT8 *)Rx+1);
 if(Mode==13)*Bytes=4097;
 if(Mode==14)*P=(VOID *)(MAX_UINTN-3);
 return EFI_SUCCESS;
}
static EFI_STATUS Pad2DspAllocate(volatile UINT32 **P,UINTN *Bytes){
 Allocations++;*P=Tx;*Bytes=Mode==4?339:340;
 if(Mode==2)return EFI_ALREADY_STARTED;if(Mode==3)Tx[0]=1;
 if(Mode==5)*P=NULL;
 return EFI_SUCCESS;
}
static EFI_STATUS Pad2DspSignal(VOID){
 Signals++;
 if(Mode==6&&Signals==1)return EFI_DEVICE_ERROR;
 if(Mode==7&&Signals==2)return EFI_DEVICE_ERROR;
 if(Signals==3){assert(Tx[9]==1);if(Mode==24)return EFI_DEVICE_ERROR;
  if(Mode==25)Rx[9]|=8;if(Mode==26)Tx[10]=1;if(Mode==27)Rx[4]=1;
  if(Mode==28)Rx[0]=0;if(Mode==29)Rx[9]=8;}
 if(Signals==4){assert(Tx[9]==0);if(Mode==30)return EFI_DEVICE_ERROR;}
 return EFI_SUCCESS;
}
static VOID Pad2DspWait(VOID){Waits++;if(Signals==3&&Mode!=23&&Waits>=3)Rx[9]|=8;}
#include "Pad2DspStopPolicy.h"
static void reset(unsigned M){
 Mode=M;Signals=Waits=Allocations=Lookups=0;memset(Tx,0,sizeof(Tx));memset(Rx,0,sizeof(Rx));memset(Other,0,sizeof(Other));memset(&mPad2DspStop,0,sizeof(mPad2DspStop));
 UINT8 *R=(VOID *)Rx;Pad2DspPut32(R,0x504d5324);Pad2DspPut32(R+4,0x101);Pad2DspPut16(R+8,2);Pad2DspPut16(R+12,16);Pad2DspPut16(R+14,1);memcpy(R+20,"slave-kernel",13);Rx[9]=2;
 if(M==8)Rx[0]=0;if(M==9)Rx[1]=0x201;if(M==15)Rx[1]=0;
 if(M==17)Rx[3]=0x110010;if(M==18)Rx[3]=0x10011;if(M==19)Rx[4]=1;
 if(M==20)Rx[9]=10;if(M==21)Rx[9]=0;
 if(M==22){Rx[3]=0x20010;memcpy((UINT8 *)Rx+40,(UINT8 *)Rx+20,20);}
}
int main(void){unsigned Cases=0;
 for(unsigned M=0;M<=30;M++){
  reset(M);EFI_STATUS S=Pad2DspPrepare();
  if(M>0&&M<23){assert(S!=EFI_SUCCESS);assert(!mPad2DspStop.Prepared&&!mPad2DspStop.Requested&&!mPad2DspStop.Acknowledged);assert(Signals<=2);}
  else{
   assert(S==EFI_SUCCESS&&mPad2DspStop.Prepared&&Signals==2&&Pad2DspOwned(0,TRUE));
   assert(Pad2DspPrepare()==EFI_ALREADY_STARTED);
   S=Pad2DspRequestStop();
   if(M==0||M==25||M==29){assert(S==EFI_SUCCESS&&mPad2DspStop.Complete&&mPad2DspStop.Acknowledged&&mPad2DspStop.Cleared&&Tx[9]==0);}
   else {assert(S!=EFI_SUCCESS&&!mPad2DspStop.Complete);if(M==26)assert(!mPad2DspStop.Cleared&&Tx[9]==1);else assert(mPad2DspStop.Cleared&&Tx[9]==0);}
   unsigned Count=Signals;assert(Pad2DspRequestStop()==EFI_ACCESS_DENIED);assert(Count==Signals);
  }
  assert(Waits<=10000);Cases++;
 }
 reset(0);assert(Pad2DspPrepare()==EFI_SUCCESS);Tx[20]=1;assert(Pad2DspRequestStop()==EFI_COMPROMISED_DATA&&!mPad2DspStop.Requested);Cases++;
 reset(0);assert(Pad2DspPrepare()==EFI_SUCCESS);Rx[9]=10;assert(Pad2DspRequestStop()==EFI_ACCESS_DENIED&&!mPad2DspStop.Requested);Cases++;
 reset(0);assert(Pad2DspPrepare()==EFI_SUCCESS);mPad2DspStop.Rx=Other;assert(Pad2DspRequestStop()==EFI_COMPROMISED_DATA&&!mPad2DspStop.Requested);Cases++;
 reset(0);assert(Pad2DspPrepare()==EFI_SUCCESS);Rx[9]=0;assert(Pad2DspRequestStop()==EFI_ACCESS_DENIED&&!mPad2DspStop.Requested);Cases++;
 /* Malformed names, target index and endian direction are parser properties. */
 reset(0);UINT8 *R=(VOID *)Rx;UINT32 V=0;UINTN I=0;
 memset(R+20,'A',16);assert(Pad2DspPeer(R,340,&V,&I)==EFI_COMPROMISED_DATA);Cases++;
 reset(0);R[35]=1;assert(Pad2DspPeer(R,340,&V,&I)==EFI_COMPROMISED_DATA);Cases++;
 reset(0);Pad2DspPut16(R+8,0);Pad2DspPut16(R+10,2);assert(Pad2DspPeer(R,340,&V,&I)==EFI_COMPROMISED_DATA);Cases++;
 reset(0);memcpy(R+40,R+20,20);memset(R+20,0,20);memcpy(R+20,"another",8);Pad2DspPut16(R+14,2);assert(Pad2DspPeer(R,340,&V,&I)==EFI_SUCCESS&&I==1&&V==2);Cases++;
 printf("DSP stop: %u ownership/negotiation/ACK/timeout/clear/error cases passed\n",Cases);
}

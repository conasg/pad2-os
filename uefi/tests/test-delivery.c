#include <assert.h>
#include <string.h>
#include "Pad2ShutdownDelivery.h"
static PAD2_SD_STATE state;
static unsigned polls,waits,sends,mode;
static int ready(void *c){(void)c;return mode!=1 && !(mode==7 && polls);}
static uint64_t send(void*c,const void*p,size_t n){(void)c;++sends;assert(n==12 && Pad2Sd32(p)==0x800a && Pad2Sd32((const unsigned char*)p+8)==0x47);return mode==2?PAD2_SD_DEVICE_ERROR:0;}
static uint64_t poll(void*c){(void)c;++polls;uint32_t p[4]={0x800a,1,0x47,0};if(mode==3)return PAD2_SD_DEVICE_ERROR;if(mode==4)p[2]=0x30;if(mode==5)p[3]=1;if(mode==8)p[0]=123;if(mode==9)p[1]=2;if(mode!=6 && mode!=7)Pad2SdReceive(&state,p,mode==5?16:12);if(mode==11)state.ReceiveStatus=PAD2_SD_DEVICE_ERROR;if(mode==12)state.ReceiveStatus=PAD2_SD_ERROR|21;return 0;}
static int done(void*c){(void)c;return mode!=10;}
static void wait(void*c){(void)c;++waits;}
int main(void){PAD2_SD_IO io={0,ready,send,poll,done,wait};for(mode=0;mode<=12;mode++){polls=waits=sends=0;uint64_t r=Pad2SdDeliver(&state,&io);assert(!state.Active);if(!mode)assert(!r&&polls==1&&sends==1);else assert(r);assert(polls<=100&&waits<=100&&sends<=1);if(mode==1)assert(!sends);if(mode==11)assert(r==PAD2_SD_DEVICE_ERROR&&polls==1);if(mode==12)assert(r==(PAD2_SD_ERROR|21)&&polls==1);}
 mode=0;polls=waits=sends=0;assert(!Pad2SdDeliver(&state,&io));assert(!state.ReceiveStatus&&polls==1);
 uint32_t p[5]={0x800a,1,0x47,0,0};memset(&state,0,sizeof(state));Pad2SdReceive(&state,p,12);assert(!state.Ack);state.Active=1;Pad2SdReceive(&state,p,8);assert(!state.Ack);Pad2SdReceive(&state,p,20);assert(state.Rejected&&!state.Ack);
}

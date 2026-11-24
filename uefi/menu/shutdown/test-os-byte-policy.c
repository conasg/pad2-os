#include <Uefi.h>
#include <assert.h>
#include <stdio.h>
#include "Pad2OsBytePolicy.h"
static unsigned F,W,N,D,R;
static EFI_STATUS resolve(VOID *C){(void)C;R++;return F==1?EFI_UNSUPPORTED:EFI_SUCCESS;}
static EFI_STATUS native(VOID *C,UINT8 *V){(void)C;N++;
 if((F==2&&N==1)||(F==8&&N==2))return EFI_DEVICE_ERROR;
 *V=N==1?(F==3?0:1):(F==9?1:0);return EFI_SUCCESS;}
static EFI_STATUS direct(VOID *C,UINT8 *V,UINT32 *B){(void)C;D++;
 if((F==4&&D==1)||(F==10&&D==2))return EFI_DEVICE_ERROR;
 *B=((F==5&&D==1)||(F==11&&D==2))?0:1;
 *V=D==1?(F==6?0:1):(F==12?1:0);return EFI_SUCCESS;}
static EFI_STATUS writeZero(VOID *C){(void)C;W++;assert(N==1&&D==1);return F==7?EFI_DEVICE_ERROR:EFI_SUCCESS;}
int main(void){PAD2_OS_BYTE_OPS O={NULL,resolve,native,direct,writeZero};
 for(F=0;F<13;F++){R=W=N=D=0;UINTN Step=0;EFI_STATUS S=Pad2OsByteTransition(&O,&Step);
 assert(R==1);assert((S==EFI_SUCCESS)==(F==0));assert(W==(F&&F<=6?0:1));
 if(!F)assert(Step==7&&N==2&&D==2);
 if(F==7)assert(N==1&&D==1);
 if(F==8||F==9)assert(N==2&&D==1);
 }
 puts("PASS: 13 transition cases; precondition failures never write; write/readback failures never retry");return 0;}
